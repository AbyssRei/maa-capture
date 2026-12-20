#include "maa-capture/Linux/PipeWireScreencap.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <spa/utils/json.h>
#include "PipeWireRoute.hpp"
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
static thread_local void (*before_conversion)() = nullptr;
extern "C" void mws_test_pw_before_conversion(void (*hook)()) { before_conversion = hook; }
static std::atomic<unsigned> wait_count {}, format_count {}, disconnect_count {};
extern "C" unsigned mws_test_pw_waits() { return wait_count.load(); }
extern "C" unsigned mws_test_pw_formats() { return format_count.load(); }
extern "C" unsigned mws_test_pw_disconnects() { return disconnect_count.load(); }
// Defer exactly the receiver's dequeue, never fabricate a frame or a Link event.
static std::atomic<bool> defer_process {}, dispatch_pending {}, fail_flush {};
static std::atomic<unsigned> deferred_count {}, buffer_count {}, pause_count {}, resume_count {};
extern "C" void mws_test_pw_defer(int fail) { fail_flush = fail != 0; defer_process = true; }
extern "C" void mws_test_pw_dispatch() { dispatch_pending = true; }
extern "C" unsigned mws_test_pw_deferred() { return deferred_count.load(); }
extern "C" unsigned mws_test_pw_buffers() { return buffer_count.load(); }
extern "C" unsigned mws_test_pw_pauses() { return pause_count.load(); }
extern "C" unsigned mws_test_pw_resumes() { return resume_count.load(); }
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

void PipeWireScreencap::reject_route(uint32_t code)
{
    if (code == MAA_WS_TARGET_CHANGED) lost_ = true;
    if (route_error_) return;
    route_error_ = code;
    incoming_.reset();
    if (wait_ != Wait::Idle) wait_ = Wait::Failed;
    disconnect_stream();
}

void PipeWireScreencap::invalidate_route()
{
    // A pause can retain the format's buffer pool. Invalidate samples, not the
    // add_buffer tags used to reject stale formats.
    ++route_epoch_;
    incoming_.reset();
    if (wait_ != Wait::Idle) wait_ = Wait::Invalidated;
    if (!terminal_ && !route_->recovering) {
        route_->recovering = true;
        if (pw_stream_) {
            // Flush capture queues and converters, not a playback drain.
#ifdef MWS_TEST_PIPEWIRE_EVENTS
            const int rc = fail_flush.exchange(false) ? -EIO : pw_stream_flush(pw_stream_, false);
#else
            const int rc = pw_stream_flush(pw_stream_, false);
#endif
            if (rc < 0) fail_queue(-rc);
            else discard_queued_buffers();
        }
    }
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    ++pause_count;
#endif
    pw_thread_loop_signal(pw_thread_loop_, false);
}

void PipeWireScreencap::fail_queue(int err)
{
    if (!route_error_) route_->native_error = err;
    reject_route(MAA_WS_CAPTURE_FAILED);
}

bool PipeWireScreencap::discard_queued_buffers()
{
    // At entry at most one payload per registered buffer can be queued. Never
    // take an extra buffer just to probe for concurrent refills under the lock.
    const auto budget = route_->registered_buffers;
    for (unsigned n = 0; n < budget; ++n) {
        auto* buffer = pw_stream_dequeue_buffer(pw_stream_);
        if (!buffer) return true;
        const int rc = pw_stream_queue_buffer(pw_stream_, buffer);
        if (rc < 0) {
            fail_queue(-rc);
            return false;
        }
    }
    // Unregistered buffers cannot hold a queued payload, and PipeWire 1.6
    // rejects time queries on a paused stream without buffers.
    if (budget == 0) return true;
    pw_time snapshot {};
    const int rc = pw_stream_get_time_n(pw_stream_, &snapshot, sizeof(snapshot));
    if (rc < 0 || snapshot.avail_buffers) {
        route_->budget_exhausted = rc >= 0;
        fail_queue(rc < 0 ? -rc : 0);
        return false;
    }
    return true;
}

void PipeWireScreencap::resume_route()
{
    if (!route_->unresolved.empty()) return;
    // The initial ACTIVE event has no old route. Never discard its only frame.
    if (route_->recovering) {
        if (pw_stream_ && !discard_queued_buffers()) return;
        route_->recovering = false;
    }
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    ++resume_count;
#endif
}

bool PipeWireScreencap::route_verified() const
{
    return route_ && route_->active && !route_->recovering && route_->unresolved.empty() &&
           route_->enumerated && !terminal_ && !lost_ && pinned_ &&
           route_->receiver != PW_ID_ANY && route_->link_id != PW_ID_ANY &&
           route_->serial == pinned_->serial && route_->cookie == pinned_->cookie;
}

bool PipeWireScreencap::source_error(uint32_t stage)
{
    if (!route_error_) return false;
    const int err = route_ ? route_->native_error : 0;
    if (route_ && route_->connect_failed) {
        error_ = capture_error(route_error_, stage, "Cannot connect PipeWire stream", method_, err, "errno");
        return true;
    }
    if (route_ && (route_->core_disconnected || route_->properties_failed)) {
        error_ = capture_error(route_error_, stage, route_->core_disconnected ? "PipeWire core disconnected" :
                               "Cannot prepare PipeWire stream or properties", method_, err, err ? "errno" : "");
        return true;
    }
    if (route_ && route_->budget_exhausted) {
        error_ = capture_error(route_error_, stage, "PipeWire queue recovery budget exhausted", method_);
        return true;
    }
    if (route_ && route_->link_error[0]) {
        error_ = capture_error(route_error_, stage, route_->link_error, method_);
        return true;
    }
    error_ = capture_error(route_error_, stage, route_error_ == MAA_WS_TARGET_CHANGED ? "PipeWire target changed" :
                           route_error_ == MAA_WS_TARGET_NOT_FOUND ? "PipeWire target not found" :
                           route_error_ == MAA_WS_CAPTURE_FAILED ? "Cannot clear PipeWire capture queue" :
                           "Cannot verify PipeWire source route", method_, err, err ? "errno" : "");
    return true;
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

PipeWireScreencap::PipeWireScreencap(CaptureTarget target, bool cache_timeout)
    : TargetScreencapBase(target, MAA_WS_METHOD_PIPEWIRE, cache_timeout)
    , authorization_(target.pipewire_fd)
    , pipewire_node_id_(target.node_id)
{
    // PipeWire global init is safe to call multiple times (uses an internal refcount).
    ::pw_init(nullptr, nullptr);
}

PipeWireScreencap::~PipeWireScreencap()
{
    close();
    ::pw_deinit();
}

// The borrowed socket may still have another owner. Closing our duplicate is
// not a server-side barrier. Only dispatch this short-lived listener while
// waiting; the stream, registry and route callbacks have already been removed.
int PipeWireScreencap::drain_disconnect()
{
    struct Barrier {
        pw_thread_loop* loop;
        int seq = -1, error = 0;
        bool done = false;
    } barrier {pw_thread_loop_};
    static const pw_core_events events {
        .version = PW_VERSION_CORE_EVENTS,
        .done = [](void* data, uint32_t id, int seq) {
            auto& b = *static_cast<Barrier*>(data);
            if (id == PW_ID_CORE && seq == b.seq) {
                b.done = true;
                pw_thread_loop_signal(b.loop, false);
            }
        },
        .error = [](void* data, uint32_t id, int, int res, const char*) {
            auto& b = *static_cast<Barrier*>(data);
            if (id == PW_ID_CORE && res < 0) {
                b.error = -res;
                pw_thread_loop_signal(b.loop, false);
            }
        },
    };
    spa_hook listener {};
    const int rc = pw_core_add_listener(pw_core_, &listener, &events, &barrier);
    if (rc < 0) return -rc;
    OnScopeLeave([&] { spa_hook_remove(&listener); });
    barrier.seq = pw_core_sync(pw_core_, PW_ID_CORE, 0);
    if (barrier.seq < 0) return -barrier.seq;
    timespec until {};
    const int clock = pw_thread_loop_get_time(pw_thread_loop_, &until, 250'000'000);
    if (clock < 0) return -clock;
    while (!barrier.done && !barrier.error) {
        const int result = pw_thread_loop_timed_wait_full(pw_thread_loop_, &until);
        if (result < 0 && result != -EINTR) return -result;
    }
    return barrier.error;
}

void PipeWireScreencap::close_internal()
{
    if (!pw_thread_loop_ && !route_) return;
    if (pw_thread_loop_) {
        LoopLocker lock(pw_thread_loop_);
        terminal_ = true;
        connected_ = false;
        wait_ = Wait::Disconnected;
        incoming_.reset();
        pw_thread_loop_signal(pw_thread_loop_, false);
        const bool drain = loop_started_ && pw_stream_ && route_ && !route_->core_disconnected;
        if (pw_core_) spa_hook_remove(&core_hook_);
        if (pw_stream_) spa_hook_remove(&stream_hook_);
        route_.reset();
        if (pw_stream_) {
            if (std::exchange(stream_connected_, false)) {
                const int rc = pw_stream_disconnect(pw_stream_);
                if (rc < 0) rollback_disconnect_error_ = -rc;
            }
            pw_stream_destroy(pw_stream_);
            pw_stream_ = nullptr;
        }
        if (drain) {
            const int err = drain_disconnect();
            if (!rollback_disconnect_error_) rollback_disconnect_error_ = err;
        }
    }
    // Only the owning API thread joins, never a callback or under the loop lock.
    if (loop_started_) {
        pw_thread_loop_stop(pw_thread_loop_);
        loop_started_ = false;
    }
    route_.reset();
    route_error_ = 0;
    ++route_epoch_;

    if (pw_core_) {
        const int rc = pw_core_disconnect(pw_core_);
        if (rc < 0 && !rollback_disconnect_error_) rollback_disconnect_error_ = -rc;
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
    format_ = {};
    incoming_.reset();
    ++generation_;
    published_generation_ = 0;
}

bool PipeWireScreencap::init()
{
    if (rollback_disconnect_error_) {
        error_ = capture_error(MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT, "PipeWire rollback failed", method_);
        return false;
    }
    if (connected_) return true;
    if (!check_authorization(error_)) return false;
    // Direct backend callers have no Manager guard. A failed attempt ends the
    // grant even before transfer; discard() is a no-op once PipeWire owns it.
    OnScopeLeave([&] {
        if (authorization_.ready()) rollback_close_error_ = authorization_.discard();
    });
    // Clear native state only; the first attempt still needs its owned FD.
    if (pw_thread_loop_ || route_) {
        invalidate_session();
        close_internal();
        if (rollback_disconnect_error_) {
            error_ = capture_error(MAA_WS_INTERNAL_ERROR, MAA_WS_STAGE_CONNECT,
                                   "Cannot release previous PipeWire session", method_, rollback_disconnect_error_, "errno");
            return false;
        }
    }

    if (lost_ || !pipewire_node_id_ || pipewire_node_id_ == PW_ID_ANY) {
        error_ = capture_error(lost_ ? MAA_WS_TARGET_CHANGED : MAA_WS_INVALID_ARGUMENT,
                               MAA_WS_STAGE_CONNECT, "Invalid or lost PipeWire target", method_);
        return false;
    }
    route_ = std::make_unique<Route>(*this);
    if (!pw_init() || !resolve_target()) {
        close_internal();
        return false;
    }

    {
        LoopLocker lock(pw_thread_loop_);
        const auto result = !terminal_ && pw_create_stream() && pw_connect_stream() ? wait_locked(true) : Wait::Failed;
        if (result == Wait::Ready) {
            connected_ = true;
            return true;
        }
        if (result != Wait::Interrupted && !source_error(MAA_WS_STAGE_CONNECT))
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
    if (pw_thread_loop_ || route_) invalidate_session();
    close_internal();
    return released;
}

void PipeWireScreencap::close()
{
    end_session();
}

bool PipeWireScreencap::release_resources()
{
    std::lock_guard guard(capture_mutex_);
    const auto stage = rollback_disconnect_error_ ? MAA_WS_STAGE_CONNECT : MAA_WS_STAGE_CAPTURE;
    const bool released = authorization_.daemon() ? ScreencapBase::release_resources() : end_session();
    // Preserve the primary Manager error and report failed teardown only once.
    if (const int err = std::exchange(rollback_disconnect_error_, 0)) {
        error_ = capture_error(MAA_WS_INTERNAL_ERROR, stage,
                               "Cannot disconnect PipeWire stream", method_, err, "errno");
        return false;
    }
    return released;
}

bool PipeWireScreencap::connected() const
{
    return connected_;
}

void PipeWireScreencap::inactive()
{
    close();
}

// ===========================================================================
// Screencap
// ===========================================================================

std::optional<Image> PipeWireScreencap::capture_image()
{
    if (!pw_thread_loop_ && !init()) return {};

    LoopLocker lock(pw_thread_loop_);
    const auto stage = operation_ ? operation_->stage : MAA_WS_STAGE_CAPTURE;
    if (source_error(stage)) return {};
    if (!connected_) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, stage, "PipeWire stream disconnected", method_);
        return {};
    }
    if (pw_stream_set_active(pw_stream_, true) < 0) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, stage, "Cannot activate PipeWire stream", method_);
        return {};
    }
    const auto result = wait_locked(false);
    if (result != Wait::Interrupted && source_error(stage)) return {};
    switch (result) {
    case Wait::Ready: break;
    case Wait::Interrupted: return {};
    case Wait::Timeout:
        // A format or route may have changed before this wait started. Report
        // that transition even without a cache; silence alone is not a failure.
        if (published_generation_ && (published_generation_ != generation_ || published_route_ != route_epoch_)) {
            published_generation_ = 0;
            error_ = capture_error(MAA_WS_LAYOUT_CHANGED, stage, "PipeWire sample format or route changed", method_);
            return {};
        }
        error_ = capture_error(MAA_WS_TIMEOUT, stage, "No new PipeWire frame", method_);
        return {};
    case Wait::Disconnected:
        error_ = capture_error(MAA_WS_TARGET_CHANGED, stage, "PipeWire stream disconnected", method_);
        return {};
    case Wait::Invalidated:
        // The waiting caller already observes this change. A subsequent idle
        // wait on the recovered stream must not report the old sample again.
        published_generation_ = 0;
        error_ = capture_error(MAA_WS_LAYOUT_CHANGED, stage, "PipeWire format invalidated", method_);
        return {};
    default:
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, stage, "PipeWire buffer or wait failed", method_);
        return {};
    }
    const auto sample_route = route_epoch_;
    auto raw = std::move(*incoming_);
    incoming_.reset();
    lock.unlock();
    invalidate_cache("new_sample");
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    if (before_conversion) before_conversion();
#endif
    const auto* info = spa_format_info(raw.format.pixel);
    Image converted;
    if (info->conversion == COLOR_NONE) converted = std::move(raw.image);
    else cvt_color(raw.image, converted, info->conversion);
    // Conversion must not block the media loop. Direct capture_image callers
    // do not have the public publisher's later sample/route checks.
    LoopLocker commit(pw_thread_loop_);
    if (source_error(stage)) return {};
    if (!connected_ || terminal_) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, stage, "PipeWire stream disconnected", method_);
        return {};
    }
    if (!route_verified() || sample_route != route_epoch_ || raw.generation != generation_) {
        error_ = capture_error(MAA_WS_LAYOUT_CHANGED, stage, "PipeWire sample expired during conversion", method_);
        return {};
    }
    published_route_ = sample_route;
    published_generation_ = raw.generation;
    return converted;
}

bool PipeWireScreencap::validate_pending_frame(const CaptureFrame& frame)
{
    std::lock_guard guard(capture_mutex_);
    const auto stage = operation_ ? operation_->stage : MAA_WS_STAGE_CAPTURE;
    if (!TargetScreencapBase::validate_pending_frame(frame)) {
        error_.stage = stage;
        return false;
    }
    if (pw_thread_loop_) {
        LoopLocker lock(pw_thread_loop_);
        if (source_error(stage)) return false;
        if (connected_ && !terminal_) {
            const bool same_generation = published_route_ == route_epoch_ && published_generation_ == generation_;
            const bool latest = frame.sample.sample_id == next_sample_ && frame.sample.session_id == capture_session_;
            if (route_verified() && same_generation && latest &&
                frame.source.pixel_width == format_.width && frame.source.pixel_height == format_.height) return true;
            // Only acknowledge the transition for this publication. Probing an
            // older frame must not invalidate a newer sample or its cache.
            if (latest && !same_generation) {
                published_generation_ = 0;
                // A final Manager check can reject an already cached copy. Do
                // not destroy a cache entry while its reference is being checked:
                // the replay path drops it on failure after this call returns.
                if (cached_frame_ && &frame != &*cached_frame_) {
                    lock.unlock();
                    invalidate_cache("stream");
                }
            }
            error_ = capture_error(MAA_WS_LAYOUT_CHANGED, stage, "PipeWire sample format expired", method_);
            return false;
        }
    }
    error_ = capture_error(MAA_WS_TARGET_CHANGED, stage, "PipeWire sample no longer current", method_);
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
        if (dispatch_pending.exchange(false)) {
            defer_process = false;
            pw_on_stream_process(this);
        }
#endif
    }
    Wait result;
    for (;;) {
        if (operation_ && !operation_->check(error_, method_)) { result = Wait::Interrupted; break; }
        if (terminal_) { result = Wait::Disconnected; break; }
        if (negotiating && (pw_stream_ ? format_.width != 0 : route_->enumerated)) { result = Wait::Ready; break; }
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
        .info = [](void* data, const pw_core_info* info) {
            auto& route = *static_cast<PipeWireScreencap*>(data)->route_;
            route.cookie = info->cookie;
            route.pin();
        },
        .done = [](void* data, uint32_t id, int seq) {
            auto& self = *static_cast<PipeWireScreencap*>(data);
            if (id == PW_ID_CORE && seq == self.route_->seq) {
                self.route_->enumerated = true;
                pw_thread_loop_signal(self.pw_thread_loop_, false);
            }
        },
        .error = pw_on_core_error,
    };
    const int rc = pw_core_add_listener(pw_core_, &core_hook_, &core_events, this);
    if (rc < 0) return failed("Cannot listen to PipeWire core", -rc);

    return true;
}

bool PipeWireScreencap::resolve_target()
{
    static const pw_registry_events events = {
        .version = PW_VERSION_REGISTRY_EVENTS,
        .global = [](void* data, uint32_t id, uint32_t, const char* type, uint32_t version, const spa_dict* props) {
            static_cast<Route*>(data)->global(id, type, version, props);
        },
        .global_remove = [](void* data, uint32_t id) { static_cast<Route*>(data)->removed(id); },
    };
    const auto failed = [&](const char* message, int err) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CONNECT, message,
                               method_, err, err ? "errno" : "");
        return false;
    };
    auto& r = *route_;
    errno = 0;
    r.registry = pw_core_get_registry(pw_core_, PW_VERSION_REGISTRY, 0);
    if (!r.registry) return failed("Cannot obtain PipeWire registry", errno);
    const int listener = pw_registry_add_listener(r.registry, &r.registry_hook, &events, &r);
    if (listener < 0) return failed("Cannot listen to PipeWire registry", -listener);
    r.seq = pw_core_sync(pw_core_, PW_ID_CORE, 0);
    if (r.seq < 0) return failed("Cannot synchronize PipeWire registry", -r.seq);
    const int started = pw_thread_loop_start(pw_thread_loop_);
    if (started < 0) return failed("Cannot start PipeWire capture loop", -started);
    loop_started_ = true;
    LoopLocker lock(pw_thread_loop_);
    const auto result = wait_locked(true);
    if (result == Wait::Interrupted || source_error(MAA_WS_STAGE_CONNECT)) return false;
    if (result != Wait::Ready) {
        error_ = capture_error(result == Wait::Timeout ? MAA_WS_TIMEOUT : MAA_WS_CAPTURE_FAILED,
                               MAA_WS_STAGE_CONNECT, "PipeWire registry unavailable", method_);
        return false;
    }
    if (!r.serial || !r.cookie || !pinned_) {
        route_error_ = !r.serial ? (pinned_ ? MAA_WS_TARGET_CHANGED : MAA_WS_TARGET_NOT_FOUND) : MAA_WS_SOURCE_MISMATCH;
        source_error(MAA_WS_STAGE_CONNECT);
        return false;
    }
    return true;
}

namespace {
// Validate the effective properties, not just the arguments to pw_stream_new.
// PipeWire applies stream.rules and process overrides inside pw_stream_connect.
bool matches_target(const pw_properties* props, uint64_t serial)
{
    if (!props) return false;
    const auto enabled = [&](const char* key) {
        const char* value = pw_properties_get(props, key);
        return value && spa_atob(value);
    };
    const char* target = pw_properties_get(props, PW_KEY_TARGET_OBJECT);
    char expected[21];
    const auto end = std::to_chars(expected, expected + sizeof(expected), serial).ptr;
    return target && std::string_view(expected, end - expected) == target && !pw_properties_get(props, PW_KEY_NODE_TARGET) &&
           enabled(PW_KEY_NODE_AUTOCONNECT) && enabled("node.dont-fallback") && enabled("node.dont-move");
}

// The native checked parser can accept a prefix and duplicate keys are not
// necessarily last-wins. Reject ambiguous selectors before applying the dict.
bool unambiguous_properties(const char* text, size_t size)
{
    spa_json top {}, entries {};
    spa_json_init(&top, text, size);
    const bool object = spa_json_enter_object(&top, &entries) > 0;
    if (!object) spa_json_init(&entries, text, size); // relaxed key=value list
    constexpr std::string_view keys[] = { PW_KEY_TARGET_OBJECT, PW_KEY_NODE_AUTOCONNECT,
                                          "node.dont-fallback", "node.dont-move" };
    bool seen[std::size(keys)] {};
    char key[1024];
    const char* value;
    int len;
    while ((len = spa_json_get_string(&entries, key, sizeof(key))) > 0) {
        if (!std::strcmp(key, PW_KEY_NODE_TARGET) || spa_json_next(&entries, &value) <= 0) return false;
        for (size_t i = 0; i < std::size(keys); ++i) {
            if (keys[i] == key && std::exchange(seen[i], true)) return false;
        }
    }
    return len == 0 && (!object || spa_json_next(&top, &value) == 0);
}
} // namespace

bool PipeWireScreencap::pw_create_stream()
{
    const auto serial = std::to_string(pinned_->serial);
    const auto failed = [&](int err) {
        route_->properties_failed = true;
        route_->native_error = err;
        reject_route(MAA_WS_CAPTURE_FAILED);
        return false;
    };
    const auto mismatch = [&] {
        reject_route(MAA_WS_SOURCE_MISMATCH);
        return false;
    };
    using Properties = std::unique_ptr<pw_properties, decltype(&pw_properties_free)>;
    errno = 0;
    Properties props(pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Screen",
        PW_KEY_TARGET_OBJECT, serial.c_str(), PW_KEY_NODE_AUTOCONNECT, "true",
        "node.dont-fallback", "true", "node.dont-move", "true", nullptr), pw_properties_free);
    if (!props) return failed(errno);
    if (!matches_target(props.get(), pinned_->serial)) return mismatch();

    // Never change the host's process environment, even temporarily.
    if (const char* node = std::getenv("PIPEWIRE_NODE"); node && serial != node) return mismatch();
    if (const char* autoconnect = std::getenv("PIPEWIRE_AUTOCONNECT"); autoconnect && !spa_atob(autoconnect))
        return mismatch();
    if (const char* text = std::getenv("PIPEWIRE_PROPS")) {
        const size_t size = std::strlen(text);
        if (!unambiguous_properties(text, size)) return mismatch();
        errno = 0;
        Properties copy(pw_properties_copy(props.get()), pw_properties_free);
        if (!copy) return failed(errno);
        spa_error_location location {};
        const int rc = pw_properties_update_string_checked(copy.get(), text, size, &location);
        if (rc == -ENOMEM) return failed(-rc);
        if (rc < 0 || !matches_target(copy.get(), pinned_->serial)) return mismatch();
    }

    // Use pw_stream_new (not pw_stream_new_simple) to avoid exception
    // unwinding ABI incompatibility between clang/libc++ and PipeWire's glibc.
    // pw_stream_new 无论成败都消费 props (失败路径内部已释放), 调用者不得再 free.
    errno = 0;
    pw_stream_ = pw_stream_new(pw_core_, "maa-capture", props.release());
    if (!pw_stream_) return failed(errno);

    static const struct pw_stream_events stream_events = {
        .version = PW_VERSION_STREAM_EVENTS,
        .state_changed = pw_on_stream_state_changed,
        .param_changed = pw_on_stream_param_changed,
        .add_buffer = tag_buffer,
        .remove_buffer = [](void* data, pw_buffer*) {
            auto& route = static_cast<PipeWireScreencap*>(data)->route_;
            if (route && route->registered_buffers) --route->registered_buffers;
        },
        .process = pw_on_stream_process,
    };
    spa_zero(stream_hook_);
    pw_stream_add_listener(pw_stream_, &stream_hook_, &stream_events, this);
    if (!matches_target(pw_stream_get_properties(pw_stream_), pinned_->serial)) return mismatch();
    return true;
}

bool PipeWireScreencap::pw_connect_stream()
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

    // The explicit target.object serial replaces the deprecated numeric selector.
    const int rc = pw_stream_connect(pw_stream_, PW_DIRECTION_INPUT, PW_ID_ANY, stream_flags, params, 3);
    if (rc < 0) {
        if (!route_error_) {
            route_->connect_failed = true;
            route_->native_error = -rc;
            reject_route(MAA_WS_CAPTURE_FAILED);
        }
        return false;
    }

    stream_connected_ = true;
    // Still under init's loop lock: do not wait, unlock or dispatch between
    // native connect and rejection. The registry Link check remains mandatory.
    if (!matches_target(pw_stream_get_properties(pw_stream_), pinned_->serial)) {
        reject_route(MAA_WS_SOURCE_MISMATCH);
        stream_connected_ = false;
        const int disconnected = pw_stream_disconnect(pw_stream_);
        if (disconnected < 0) rollback_disconnect_error_ = -disconnected;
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
        if (!self->route_error_ && self->route_) {
            // A transport failure alone does not permanently invalidate the pin.
            self->route_->core_disconnected = true;
            self->route_->native_error = -res;
            self->route_error_ = self->pw_stream_ ? MAA_WS_TARGET_CHANGED : MAA_WS_CAPTURE_FAILED;
        }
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

    if (new_state == PW_STREAM_STATE_PAUSED || new_state == PW_STREAM_STATE_STREAMING) {
        self->route_->identify(pw_stream_get_node_id(self->pw_stream_));
    }
    else if (new_state == PW_STREAM_STATE_ERROR) {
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
#ifdef MWS_TEST_PIPEWIRE_EVENTS
    ++buffer_count;
#endif
    ++self->route_->registered_buffers;
    buffer->user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(self->generation_));
}

void PipeWireScreencap::pw_on_stream_process(void* data)
{
    auto* self = static_cast<PipeWireScreencap*>(data);

#ifdef MWS_TEST_PIPEWIRE_EVENTS
    if (defer_process) {
        ++deferred_count;
        return;
    }
#endif
    // Drain the ready queue, keeping only the newest buffer.
    struct pw_buffer* latest = nullptr;
    while (struct pw_buffer* buf = pw_stream_dequeue_buffer(self->pw_stream_)) {
        if (latest) {
            const int rc = pw_stream_queue_buffer(self->pw_stream_, latest);
            if (rc < 0) {
                // The newer buffer is already ours. Return it once, but keep
                // the first error even if this second return also fails.
                const int cleanup = pw_stream_queue_buffer(self->pw_stream_, buf);
                self->fail_queue(-rc);
                if (cleanup < 0 && g_log_sink) {
                    try {
                        g_log_sink(LogLevel::Warn, "event=pipewire_buffer_return_failed native=" +
                                   std::to_string(-cleanup) + " domain=errno primary_preserved=1");
                    } catch (...) { /* Never unwind a diagnostic through the native callback. */ }
                }
                return;
            }
        }
        latest = buf;
    }

    if (!latest) {
        return;
    }

    const bool requested = self->wait_ == Wait::Waiting && self->route_verified() &&
        reinterpret_cast<uintptr_t>(latest->user_data) == self->generation_;
    bool copied = false;
    if (requested) {
        try {
            auto* buf = latest->buffer;
            copied = buf && buf->n_datas && buf->datas && self->copy_raw_frame(buf);
        } catch (...) { /* No C++ exception may escape the PipeWire callback. */ }
    }
    const int rc = pw_stream_queue_buffer(self->pw_stream_, latest);
    if (rc < 0) {
        self->fail_queue(-rc);
        return;
    }
    if (requested && self->wait_ == Wait::Waiting) {
        self->wait_ = copied ? Wait::Ready : Wait::Failed;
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
