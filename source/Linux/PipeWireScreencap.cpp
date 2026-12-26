#include "maa-capture/Linux/PipeWireScreencap.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <system_error>
#include <utility>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <drm/drm_fourcc.h>
#include <linux/dma-buf.h>

#include <pipewire/pipewire.h>
#include <pipewire/stream.h>
#include <pipewire/thread-loop.h>
#include <spa/param/buffers.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/raw.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>

#include <chrono>

#include "maa-capture/Image.hpp"
#include "maa-capture/Logger.h"

MWS_NS_BEGIN

#ifdef MWS_TEST_PIPEWIRE_EVENTS
// Only the isolated test library, one stream per process. Observe callbacks
// without touching Manager concurrently or blocking the PipeWire loop.
static std::atomic<unsigned> wait_count {}, format_count {}, disconnect_count {};
extern "C" unsigned mws_test_pw_waits() { return wait_count.load(); }
extern "C" unsigned mws_test_pw_formats() { return format_count.load(); }
extern "C" unsigned mws_test_pw_disconnects() { return disconnect_count.load(); }
#endif

// ===========================================================================
// File-scope helpers
// ===========================================================================

// ---------------------------------------------------------------------------
// loop 等待与持锁
// ---------------------------------------------------------------------------

// RAII 持锁: 析构解锁兜底所有返回路径; unlock() 可提前释放 (幂等)
class LoopLocker
{
public:
    explicit LoopLocker(pw_thread_loop* loop)
        : loop_(loop)
    {
        pw_thread_loop_lock(loop_);
    }

    ~LoopLocker()
    {
        if (loop_) {
            pw_thread_loop_unlock(loop_);
        }
    }

    LoopLocker(const LoopLocker&) = delete;
    LoopLocker& operator=(const LoopLocker&) = delete;

    void unlock()
    {
        if (loop_) {
            pw_thread_loop_unlock(loop_);
            loop_ = nullptr;
        }
    }

private:
    pw_thread_loop* loop_ = nullptr;
};

// ---------------------------------------------------------------------------
// SPA 格式表与格式解析
// ---------------------------------------------------------------------------

struct SpaFormatInfo
{
    enum spa_video_format format;
    int channels;
    ColorConversionCode conversion; // COLOR_NONE 表示无需转换 (本身即为 BGR)
};

static constexpr SpaFormatInfo kSpaFormatTable[] = {
    { SPA_VIDEO_FORMAT_BGRA, 4, COLOR_BGRA2BGR }, { SPA_VIDEO_FORMAT_BGRx, 4, COLOR_BGRA2BGR },
    { SPA_VIDEO_FORMAT_RGBA, 4, COLOR_RGBA2BGR }, { SPA_VIDEO_FORMAT_RGBx, 4, COLOR_RGBA2BGR },
    { SPA_VIDEO_FORMAT_RGB, 3, COLOR_RGB2BGR },   { SPA_VIDEO_FORMAT_BGR, 3, COLOR_NONE },
    { SPA_VIDEO_FORMAT_YUY2, 2, COLOR_YUV2BGR_YUY2 },
};

static const SpaFormatInfo* spa_format_info(enum spa_video_format format)
{
    for (const auto& info : kSpaFormatTable) {
        if (info.format == format) {
            return &info;
        }
    }
    return nullptr;
}

// SPA treats an uncollectable optional property as absent. A negotiated
// Format must not silently lose color/layout identity or select a candidate
// from EnumFormat. Choice(None) is fixed; the SPA parser unwraps its child.
static bool fixed_video_property(const spa_pod_prop& prop)
{
    char kind; // SPA parser format code for the expected fixed value
    switch (prop.key) {
    case SPA_FORMAT_mediaType:
    case SPA_FORMAT_mediaSubtype:
    case SPA_FORMAT_VIDEO_format:
    case SPA_FORMAT_VIDEO_interlaceMode:
    case SPA_FORMAT_VIDEO_multiviewMode:
    case SPA_FORMAT_VIDEO_multiviewFlags:
    case SPA_FORMAT_VIDEO_chromaSite:
    case SPA_FORMAT_VIDEO_colorRange:
    case SPA_FORMAT_VIDEO_colorMatrix:
    case SPA_FORMAT_VIDEO_transferFunction:
    case SPA_FORMAT_VIDEO_colorPrimaries:
        kind = 'I'; break;
    case SPA_FORMAT_VIDEO_size:
        kind = 'R'; break;
    case SPA_FORMAT_VIDEO_views:
        kind = 'i'; break;
    case SPA_FORMAT_VIDEO_modifier:
        if (prop.flags & SPA_POD_PROP_FLAG_DONT_FIXATE) return false;
        kind = 'l'; break;
    default:
        return true;
    }
    const auto* value = &prop.value;
    if (value->type == SPA_TYPE_Choice &&
        (!spa_pod_is_choice(value) || SPA_POD_CHOICE_TYPE(value) != SPA_CHOICE_None ||
         SPA_POD_CHOICE_N_VALUES(value) == 0)) return false;
    return spa_pod_parser_can_collect(value, kind);
}

static spa_video_info_raw parse_video_format(const spa_pod* param)
{
    if (!spa_pod_is_object_type(param, SPA_TYPE_OBJECT_Format)) return {};
    const spa_pod_prop* prop;
    SPA_POD_OBJECT_FOREACH(reinterpret_cast<const spa_pod_object*>(param), prop) {
        if (!fixed_video_property(*prop)) return {};
    }
    uint32_t type = 0, subtype = 0;
    spa_video_info_raw raw {};
    if (spa_format_parse(param, &type, &subtype) < 0 || type != SPA_MEDIA_TYPE_video ||
        subtype != SPA_MEDIA_SUBTYPE_raw || spa_format_video_raw_parse(param, &raw) < 0) return {};
    return raw;
}

// ---------------------------------------------------------------------------
// 缓冲区 CPU 映射
// ---------------------------------------------------------------------------

// CPU 读 dma-buf 映射前后必须用 DMA_BUF_IOCTL_SYNC 成对打括号:
// 驱动对 buffer 可能给缓存映射, 不显式同步会读到设备未写完的残帧 (实测出现过)
static bool dma_buf_sync_access(int fd, bool start)
{
    struct dma_buf_sync sync = {
        .flags = static_cast<__u64>(DMA_BUF_SYNC_READ | (start ? DMA_BUF_SYNC_START : DMA_BUF_SYNC_END)),
    };
    if (ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync) < 0) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            LogWarn << "DMA_BUF_IOCTL_SYNC failed: " << strerror(errno);
        }
        return false;
    }
    return true;
}

// RAII: mmap 与 DMA_BUF_IOCTL_SYNC 括号的成对管理, 失败时 ptr() 为空
class ScopedBufferMap
{
public:
    ScopedBufferMap(const struct spa_data& data, size_t dmabuf_map_size)
    {
        ptr_ = data.data;
        if (ptr_) {
            return;
        }

        if (data.type == SPA_DATA_MemFd && data.fd >= 0) {
            size_ = data.maxsize > 0 ? data.maxsize : data.chunk ? data.chunk->size : 0;
            if (size_ > 0) {
                ptr_ = mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, data.fd, 0);
                if (ptr_ == MAP_FAILED) {
                    ptr_ = nullptr;
                    LogError << "mmap of PipeWire buffer failed: " << strerror(errno);
                }
                else {
                    fd_ = data.fd;
                }
            }
        }
        else if (data.type == SPA_DATA_DmaBuf && data.fd >= 0) {
            // GBM 可能给 stride 加 padding, 映射不足 stride*height 会越界触发 SIGBUS
            size_ = dmabuf_map_size;
            ptr_ = mmap(nullptr, size_, PROT_READ, MAP_SHARED, data.fd, 0);
            if (ptr_ == MAP_FAILED) {
                ptr_ = nullptr;
                LogError << "mmap of DMA-BUF buffer failed: " << strerror(errno);
            }
            else {
                fd_ = data.fd;
                synced_ = dma_buf_sync_access(data.fd, true);
            }
        }
        else {
            LogError << "Unsupported buffer type: " << data.type;
        }
    }

    ~ScopedBufferMap()
    {
        if (fd_ < 0) {
            return;
        }
        // 读完后先 END 同步再 munmap, 保证 ioctl 括号成对
        if (synced_) {
            dma_buf_sync_access(fd_, false);
        }
        munmap(ptr_, size_);
    }

    ScopedBufferMap(const ScopedBufferMap&) = delete;
    ScopedBufferMap& operator=(const ScopedBufferMap&) = delete;

    void* ptr() const { return ptr_; }

private:
    void* ptr_ = nullptr;
    int fd_ = -1;
    size_t size_ = 0;
    bool synced_ = false;
};

// ---------------------------------------------------------------------------
// 协商参数 POD
// ---------------------------------------------------------------------------

// 官方 DMA-BUF 协商文档要求消费者声明两个 EnumFormat:
// 带 modifier 的在前 (DMA-BUF), 不带的作 shm fallback;
// modifier 仅声明 Linear, 保证 CPU 可直接 mmap.
// 多声明几种格式: producer 可能 fixate 非 BGRA 格式, 均可按 kSpaFormatTable 转换.
static const struct spa_pod* make_video_format_pod(struct spa_pod_builder& b, bool with_modifier)
{
    static const struct spa_rectangle kDefRect = { 1280, 720 };
    static const struct spa_rectangle kMinRect = { 1, 1 };
    static const struct spa_rectangle kMaxRect = { 4096, 4096 };
    static const struct spa_fraction kDefFps = { 30, 1 };
    static const struct spa_fraction kMinFps = { 0, 1 };
    static const struct spa_fraction kMaxFps = { 1000, 1 };

    struct spa_pod_frame f[1];
    spa_pod_builder_push_object(&b, &f[0], SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
    spa_pod_builder_add(
        &b,
        SPA_FORMAT_mediaType,
        SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype,
        SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,
        SPA_POD_CHOICE_ENUM_Id(
            7,
            SPA_VIDEO_FORMAT_RGB,
            SPA_VIDEO_FORMAT_RGBA,
            SPA_VIDEO_FORMAT_RGBx,
            SPA_VIDEO_FORMAT_BGR,
            SPA_VIDEO_FORMAT_BGRA,
            SPA_VIDEO_FORMAT_BGRx,
            SPA_VIDEO_FORMAT_YUY2),
        SPA_FORMAT_VIDEO_size,
        SPA_POD_CHOICE_RANGE_Rectangle(&kDefRect, &kMinRect, &kMaxRect),
        SPA_FORMAT_VIDEO_framerate,
        SPA_POD_CHOICE_RANGE_Fraction(&kDefFps, &kMinFps, &kMaxFps),
        0);
    if (with_modifier) {
        spa_pod_builder_add(&b, SPA_FORMAT_VIDEO_modifier, SPA_POD_Long(DRM_FORMAT_MOD_LINEAR), 0);
    }
    return static_cast<const struct spa_pod*>(spa_pod_builder_pop(&b, &f[0]));
}

// ===========================================================================
// Lifecycle
// ===========================================================================

PipeWireScreencap::Authorization::Authorization(int borrowed)
{
    if (borrowed == -1) return;
    do {
        fd_ = ::fcntl(borrowed, F_DUPFD_CLOEXEC, 3);
    } while (fd_ < 0 && errno == EINTR);
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "Duplicate PipeWire FD");
    state_ = State::Ready;
}

int PipeWireScreencap::Authorization::transfer()
{
    state_ = State::Consumed;
    return std::exchange(fd_, -1);
}

int PipeWireScreencap::Authorization::discard() noexcept
{
    if (!ready()) return 0;
    state_ = State::Released;
    // Never retry close on Linux: the number may already have been reused.
    return ::close(std::exchange(fd_, -1)) == 0 ? 0 : errno;
}

PipeWireScreencap::PipeWireScreencap(CaptureTarget target)
    : TargetScreencapBase(target, MAA_WS_METHOD_PIPEWIRE, true)
    , authorization_(target.pipewire_fd)
    , pipewire_node_id_(target.node_id)
{
    // PipeWire global init is safe to call multiple times (uses an internal refcount).
    ::pw_init(nullptr, nullptr);
}

PipeWireScreencap::~PipeWireScreencap()
{
    close();
}

void PipeWireScreencap::close_internal()
{
    // Tear down PipeWire objects in reverse order of creation.
    // This is safe even if some pointers are null (checks before use).

    if (pw_thread_loop_) {
        pw_thread_loop_stop(pw_thread_loop_);
    }

    if (pw_stream_) {
        spa_hook_remove(&stream_hook_);
        pw_stream_destroy(pw_stream_);
        pw_stream_ = nullptr;
    }

    if (pw_core_) {
        spa_hook_remove(&core_hook_);
        pw_core_disconnect(pw_core_);
        pw_core_ = nullptr;
    }

    if (pw_context_) {
        pw_context_destroy(pw_context_);
        pw_context_ = nullptr;
    }

    if (pw_thread_loop_) {
        pw_thread_loop_destroy(pw_thread_loop_);
        pw_thread_loop_ = nullptr;
    }

    connected_ = false;
    terminal_ = false;
    wait_ = Wait::Idle;
    frame_timeout_count_ = 0;
    format_ = {};
    incoming_.reset();
    ++generation_;
    published_generation_ = 0;
}

bool PipeWireScreencap::init()
{
    if (connected_) {
        return true;
    }

    if (!check_authorization(error_)) return false;
    // Direct backend callers have no Manager guard. A failed attempt ends the
    // grant even before transfer; discard() is a no-op once PipeWire owns it.
    OnScopeLeave([&] {
        if (authorization_.ready()) rollback_close_error_ = authorization_.discard();
    });
    // Clear native state only; the first attempt still needs its owned FD.
    close_internal();

    if (!pw_init() || !pw_create_stream() || !pw_connect_stream(pipewire_node_id_)) {
        close_internal();
        return false;
    }

    {
        LoopLocker lock(pw_thread_loop_);
        const auto result = wait_locked(true);
        if (result == Wait::Ready) {
            connected_ = true;
            return true;
        }
        if (result != Wait::Interrupted)
            error_ = capture_error(result == Wait::Timeout ? MAA_WS_TIMEOUT : MAA_WS_CAPTURE_FAILED,
                                   MAA_WS_STAGE_CONNECT, "PipeWire format negotiation failed", method_);
    }
    close_internal(); // Never stop the loop under its lock.
    return false;
}

bool PipeWireScreencap::check_authorization(MaaWSError& error) const
{
    if (authorization_.daemon() || authorization_.ready()) return true;
    error = capture_error(MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT,
                          "Portal authorization ended; create a new Manager with a new FD", method_);
    return false;
}

bool PipeWireScreencap::discard_authorization(uint32_t stage, MaaWSError& error) noexcept
{
    // A failed close during init must reach Manager rollback without retrying
    // the descriptor or replacing the original connection error during init.
    if (rollback_close_error_) stage = MAA_WS_STAGE_CONNECT;
    const int err = rollback_close_error_ ? std::exchange(rollback_close_error_, 0) : authorization_.discard();
    if (!err) return true;
    error = capture_error(MAA_WS_INTERNAL_ERROR, stage, "Cannot close PipeWire FD", method_, err, "errno");
    return false;
}

bool PipeWireScreencap::end_session()
{
    std::lock_guard guard(capture_mutex_);
    const bool released = discard_authorization(MAA_WS_STAGE_CAPTURE, error_);
    close_internal();
    invalidate_session();
    return released;
}

void PipeWireScreencap::close()
{
    end_session();
}

bool PipeWireScreencap::release_resources()
{
    if (!authorization_.daemon()) return end_session();
    return ScreencapBase::release_resources();
}

bool PipeWireScreencap::connected() const
{
    return connected_;
}

void PipeWireScreencap::inactive()
{
    // A one-shot connection cannot be resumed, even after a failed first frame.
    if (!authorization_.daemon()) {
        close();
        return;
    }
    if (!pw_stream_ || !pw_thread_loop_) {
        return;
    }

    // 停流使 producer 停止渲染; 已停用时为 no-op
    LoopLocker lock(pw_thread_loop_);
    pw_stream_set_active(pw_stream_, false);
    published_generation_ = 0;
    frame_timeout_count_ = 0;
}

// ===========================================================================
// Screencap
// ===========================================================================

std::optional<Image> PipeWireScreencap::capture_image()
{
    if (pw_thread_loop_ && !connected_) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "PipeWire stream disconnected", method_);
        return {};
    }
    if (!pw_thread_loop_ && !init()) return {};

    LoopLocker lock(pw_thread_loop_);
    if (published_generation_ && published_generation_ != generation_) {
        // Do not count timeouts from a previous format against a new one.
        published_generation_ = 0;
        frame_timeout_count_ = 0;
    }
    if (pw_stream_set_active(pw_stream_, true) < 0) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Cannot activate PipeWire stream", method_);
        return {};
    }
    switch (wait_locked(false)) {
    case Wait::Ready: break;
    case Wait::Interrupted: return {};
    case Wait::Timeout:
        // Preserve the legacy three-replay limit in the isolated build. Only
        // the public publisher owns a replayable frame and its sample identity.
        if (frame_timeout_count_ < 4) ++frame_timeout_count_;
        error_ = frame_timeout_count_ <= 3
            ? capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "No new PipeWire frame", method_)
            : capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "PipeWire producer stalled", method_);
        return {};
    case Wait::Disconnected:
        error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "PipeWire stream disconnected", method_);
        return {};
    case Wait::Invalidated:
        error_ = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "PipeWire format invalidated", method_);
        return {};
    default:
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "PipeWire buffer or wait failed", method_);
        return {};
    }
    auto raw = std::move(*incoming_);
    incoming_.reset();
    lock.unlock();
    frame_timeout_count_ = 0;
    invalidate_cache("new_sample");
    const auto* info = spa_format_info(raw.format.pixel);
    Image converted;
    if (info->conversion == COLOR_NONE) converted = std::move(raw.image);
    else cvt_color(raw.image, converted, info->conversion);
    published_generation_ = raw.generation;
    return converted;
}

bool PipeWireScreencap::validate_pending_frame(const CaptureFrame& frame)
{
    std::lock_guard guard(capture_mutex_);
    if (!TargetScreencapBase::validate_pending_frame(frame)) return false;
    if (pw_thread_loop_) {
        LoopLocker lock(pw_thread_loop_);
        if (connected_ && !terminal_) {
            if (published_generation_ == generation_ && frame.sample.sample_id == next_sample_ &&
                frame.source.pixel_width == format_.width && frame.source.pixel_height == format_.height) return true;
            error_ = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "PipeWire sample format expired", method_);
            return false;
        }
    }
    error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "PipeWire sample no longer current", method_);
    return false;
}

// Caller holds the loop lock. Cancellation has no loop callback, so poll it
// without restarting the overall timeout on unrelated wakeups.
PipeWireScreencap::Wait PipeWireScreencap::wait_locked(bool negotiating)
{
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + seconds(3);
    if (!negotiating) {
        if (terminal_) return Wait::Disconnected;
        if (!format_.width) return Wait::Invalidated;
        wait_ = Wait::Waiting;
#ifdef MWS_TEST_PIPEWIRE_EVENTS
        ++wait_count;
#endif
    }
    Wait result;
    for (;;) {
        if (operation_ && !operation_->check(error_, method_)) { result = Wait::Interrupted; break; }
        if (terminal_) { result = Wait::Disconnected; break; }
        if (negotiating && format_.width) { result = Wait::Ready; break; }
        if (!negotiating && wait_ != Wait::Waiting) { result = wait_; break; }
        auto remaining = duration_cast<nanoseconds>(deadline - steady_clock::now());
        if (remaining <= nanoseconds::zero()) { result = Wait::Timeout; break; }
        if (operation_) remaining = std::min(remaining, duration_cast<nanoseconds>(milliseconds(operation_->poll_ms())));
        timespec until {};
        if (pw_thread_loop_get_time(pw_thread_loop_, &until, remaining.count()) < 0) { result = Wait::Failed; break; }
        int rc = pw_thread_loop_timed_wait_full(pw_thread_loop_, &until);
        if (rc < 0 && rc != -ETIMEDOUT && rc != -EINTR) { result = Wait::Failed; break; }
    }
    wait_ = Wait::Idle;
    if (result != Wait::Ready) incoming_.reset();
    return result;
}

// ===========================================================================
// PipeWire setup
// ===========================================================================

bool PipeWireScreencap::pw_init()
{
    const auto failed = [&](const char* message, int err) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CONNECT, message,
                               method_, err, err ? "errno" : "");
        LogError << message;
        return false; // init() owns partial native cleanup.
    };
    errno = 0;
    pw_thread_loop_ = pw_thread_loop_new("maa-capture", nullptr);
    if (!pw_thread_loop_) return failed("Failed to create PipeWire thread loop", errno);

    struct pw_loop* loop = pw_thread_loop_get_loop(pw_thread_loop_);
    errno = 0;
    pw_context_ = pw_context_new(loop, nullptr, 0);
    if (!pw_context_) return failed("Failed to create PipeWire context", errno);

    errno = 0;
    if (!authorization_.daemon()) {
        // PipeWire consumes the duplicate even when connection setup fails.
        pw_core_ = pw_context_connect_fd(pw_context_, authorization_.transfer(), nullptr, 0);
    }
    else {
        // 连接会话 PipeWire daemon (窗口捕获路径)
        pw_core_ = pw_context_connect(pw_context_, nullptr, 0);
    }
    if (!pw_core_) return failed("Failed to connect to PipeWire", errno);

    // Register core event listener for error detection (e.g. EPIPE on disconnect).
    static const struct pw_core_events core_events = {
        .version = PW_VERSION_CORE_EVENTS,
        .error = pw_on_core_error,
    };
    if (pw_core_add_listener(pw_core_, &core_hook_, &core_events, this) < 0) return false;

    return true;
}

bool PipeWireScreencap::pw_create_stream()
{
    struct pw_properties* props =
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Screen", nullptr);

    // Use pw_stream_new (not pw_stream_new_simple) to avoid exception
    // unwinding ABI incompatibility between clang/libc++ and PipeWire's glibc.
    // pw_stream_new 无论成败都消费 props (失败路径内部已释放), 调用者不得再 free.
    pw_stream_ = pw_stream_new(pw_core_, "maa-capture", props);
    if (!pw_stream_) {
        LogError << "Failed to create PipeWire stream: " << strerror(errno);
        return false;
    }

    static const struct pw_stream_events stream_events = {
        .version = PW_VERSION_STREAM_EVENTS,
        .state_changed = pw_on_stream_state_changed,
        .param_changed = pw_on_stream_param_changed,
        .add_buffer = tag_buffer,
        .process = pw_on_stream_process,
    };
    spa_zero(stream_hook_);
    pw_stream_add_listener(pw_stream_, &stream_hook_, &stream_events, this);

    return true;
}

bool PipeWireScreencap::pw_connect_stream(uint32_t node_id)
{
    uint8_t buffer[4096];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buffer, sizeof(buffer));

    const struct spa_pod* fmt_dmabuf = make_video_format_pod(b, true);
    const struct spa_pod* fmt_shm = make_video_format_pod(b, false);

    int32_t data_types = (1 << SPA_DATA_MemFd) | (1 << SPA_DATA_DmaBuf);
    const struct spa_pod* buf_pod = (const struct spa_pod*)spa_pod_builder_add_object(
        &b,
        SPA_TYPE_OBJECT_ParamBuffers,
        SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_dataType,
        SPA_POD_CHOICE_FLAGS_Int(data_types),
        0);

    const struct spa_pod* params[3] = { fmt_dmabuf, fmt_shm, buf_pod };

    constexpr auto stream_flags =
        static_cast<enum pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_DONT_RECONNECT | PW_STREAM_FLAG_MAP_BUFFERS);

    // Start the bg thread BEFORE pw_stream_connect
    if (pw_thread_loop_start(pw_thread_loop_) < 0) {
        LogError << "Failed to start pw_thread_loop";
        return false;
    }

    int ret = 0;
    {
        LoopLocker lock(pw_thread_loop_);
        ret = pw_stream_connect(pw_stream_, PW_DIRECTION_INPUT, node_id, stream_flags, params, 3);
    }

    if (ret < 0) {
        LogError << "Failed to connect PipeWire stream to node" << node_id;
        return false;
    }

    return true;
}

// ===========================================================================
// PipeWire callbacks
// ===========================================================================

void PipeWireScreencap::pw_on_core_error(void* data, uint32_t id, int seq, int res, const char* message)
{
    auto* self = static_cast<PipeWireScreencap*>(data);
    LogError << "PipeWire core error: id=" << id << " seq=" << seq << " res=" << res << " msg=" << (message ? message : "");

    if (id == PW_ID_CORE && res == -EPIPE) {
        self->disconnect_stream();
    }
}

void PipeWireScreencap::pw_on_stream_state_changed(
    void* data,
    enum pw_stream_state old_state,
    enum pw_stream_state new_state,
    const char* error)
{
    auto* self = static_cast<PipeWireScreencap*>(data);
    (void)old_state;

    if (new_state == PW_STREAM_STATE_ERROR) {
        LogError << "PipeWire stream error: " << (error ? error : "(unknown)");
        self->disconnect_stream();
    }
    else if (new_state == PW_STREAM_STATE_UNCONNECTED) {
        LogError << "PipeWire stream disconnected";
        self->disconnect_stream();
    }
}

void PipeWireScreencap::pw_on_stream_param_changed(void* data, uint32_t id, const struct spa_pod* param)
{
    auto* self = static_cast<PipeWireScreencap*>(data);

    if (id != SPA_PARAM_Format || self->terminal_) return;
    Format format;
    if (param) {
        const auto raw = parse_video_format(param);
        if (raw.size.width && raw.size.height && spa_format_info(raw.format)) {
            format = {raw.size.width, raw.size.height, raw.format, raw.flags, raw.modifier,
                      raw.color_range, raw.color_matrix, raw.transfer_function, raw.color_primaries,
                      raw.chroma_site, raw.interlace_mode, raw.views, raw.multiview_mode, raw.multiview_flags};
        }
    }
    self->change_format(format);
}

void PipeWireScreencap::change_format(Format format)
{
    if (format == format_) return;
    format_ = format;
    ++generation_;
    incoming_.reset();
    if (wait_ != Wait::Idle) wait_ = Wait::Invalidated;
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    ++format_count;
#endif
    pw_thread_loop_signal(pw_thread_loop_, false);
}

void PipeWireScreencap::disconnect_stream()
{
    terminal_ = true;
    connected_ = false;
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    ++disconnect_count;
#endif
    change_format({});
    pw_thread_loop_signal(pw_thread_loop_, false);
}

void PipeWireScreencap::tag_buffer(void* data, pw_buffer* buffer)
{
    // A buffer from an earlier negotiation must not revive after A -> B -> A.
    auto* self = static_cast<PipeWireScreencap*>(data);
    buffer->user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(self->generation_));
}

void PipeWireScreencap::pw_on_stream_process(void* data)
{
    auto* self = static_cast<PipeWireScreencap*>(data);

    // 排空只留最新: requeue 是零拷贝链表操作, 保证交付请求之后的最新画面
    struct pw_buffer* latest = nullptr;
    while (struct pw_buffer* buf = pw_stream_dequeue_buffer(self->pw_stream_)) {
        if (latest) {
            pw_stream_queue_buffer(self->pw_stream_, latest);
        }
        latest = buf;
    }

    if (!latest) {
        return;
    }

    const bool requested = self->wait_ == Wait::Waiting && !self->terminal_ &&
        reinterpret_cast<uintptr_t>(latest->user_data) == self->generation_;
    bool copied = false;
    if (requested) {
        try {
            auto* buf = latest->buffer;
            copied = buf && buf->n_datas && buf->datas && self->copy_raw_frame(buf);
        } catch (...) { /* No C++ exception may escape the PipeWire callback. */ }
    }
    const int rc = pw_stream_queue_buffer(self->pw_stream_, latest);
    if (requested && self->wait_ == Wait::Waiting) {
        self->wait_ = copied && rc >= 0 ? Wait::Ready : Wait::Failed;
        pw_thread_loop_signal(self->pw_thread_loop_, false);
    }
}

// ===========================================================================
// Frame processing
// ===========================================================================

bool PipeWireScreencap::copy_raw_frame(const struct spa_buffer* spa_buf)
{
    const auto width = format_.width, height = format_.height;
    const auto* info = spa_format_info(format_.pixel);
    if (!info || !width || !height || width > INT32_MAX / info->channels || height > INT32_MAX) return false;
    const auto& data = spa_buf->datas[0];
    const auto* chunk = data.chunk;
    if (!chunk || !chunk->size || chunk->stride < 0 || (chunk->flags & SPA_CHUNK_FLAG_CORRUPTED)) return false;
    const uint32_t row_bytes = width * info->channels;
    const uint32_t stride = chunk->stride ? static_cast<uint32_t>(chunk->stride) : row_bytes;
    const uint64_t span = uint64_t(height - 1) * stride + row_bytes;
    if (stride < row_bytes || span > chunk->size || chunk->offset > data.maxsize ||
        span > data.maxsize - chunk->offset || (!data.data && data.mapoffset)) return false;

    ScopedBufferMap map(data, chunk->offset + span);
    if (!map.ptr()) return false;
    auto* src = static_cast<const uint8_t*>(map.ptr()) + chunk->offset;
    Image frame(height, width, info->channels);
    if (stride == row_bytes) std::memcpy(frame.data, src, span);
    else for (uint32_t row = 0; row < height; ++row) {
        std::memcpy(frame.data + row * frame.step, src + size_t(row) * stride, row_bytes);
    }
    incoming_.emplace(RawFrame {std::move(frame), format_, generation_});

    return true;
}

MWS_NS_END
