#pragma once

// ============================================================================
// PipeWire 截图单元（Linux）
//
// 提取自 MaaFramework source/MaaLinuxControlUnit/Screencap/PipeWireScreencap.h/.cpp
// （cv::Mat → mws::Image，接口适配独立库 ScreencapBase：
//   init() 折叠为 screencap() 首次调用时的惰性连接）。
//
// 两种连接模式：
//   1. Portal FD：外部（如 xdg-desktop-portal 的 ScreenCast 会话 / KWin 路径）
//      创建时借用 PipeWire fd，库只持有并移交专用副本；原件由调用方关闭
//   2. 会话 daemon：不给 fd，连接当前会话的 PipeWire daemon 并附加到指定节点
//      （如 gamescope 的 Video/Source 节点）
//
// 帧尺寸永远取协商出的流格式，而不采用调用方传入的尺寸。
//
// 线程安全：init()/close()/screencap() 不可并发调用，但 screencap() 可以在
// 与 init()/close() 不同的线程上执行——前提是调用方自行串行化。
// 跨线程状态（帧快照、协商格式、等待状态）遵循 pw_thread_loop 的
// 纪律：消费侧代码持 loop 锁访问，回调运行在 loop 线程，持锁期间 loop 停摆。
// 握手使用 pw_thread_loop_timed_wait_full()/pw_thread_loop_signal()。
// ============================================================================

// 注意：编译进库需要在 CMake 配置期找到 libpipewire-0.3 >= 1.1.0 与 libdrm
// （正式 Linux 构建按依赖探测编入；MWS_BUILD_PIPEWIRE_TESTS 另建带测试事件接口的测试库）。

#if !defined(__linux__)
#error "PipeWireScreencap is Linux-only"
#endif

#include <atomic>
#include <cstdint>
#include <string>

#include <memory>

#include <spa/utils/hook.h>

#include <pipewire/stream.h>
#include <spa/param/video/raw.h>

#include "maa-capture/Common.h"
#include "maa-capture/Image.hpp"
#include "maa-capture/ScreencapBase.h"

/* Forward-declare PipeWire types (they are C types, not in any C++ namespace) */
struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_stream;
struct spa_buffer;
struct spa_pod;

MWS_NS_BEGIN

class PipeWireScreencap : public TargetScreencapBase
{
public:
    explicit PipeWireScreencap(CaptureTarget target, bool cache_timeout = false);
    ~PipeWireScreencap() override;

    PipeWireScreencap(const PipeWireScreencap&) = delete;
    PipeWireScreencap& operator=(const PipeWireScreencap&) = delete;

    // 建立连接并等待格式协商完成（超时失败）。重复调用安全。
    bool init();

    void close();
    bool connected() const;

    std::optional<Image> capture_image() override;

    void inactive() override;
    bool release_resources() override;
    bool check_authorization(MaaWSError& error) const;
    bool discard_authorization(uint32_t stage, MaaWSError& error) noexcept;
    bool validate_pending_frame(const CaptureFrame& frame) override;

private:
    friend struct PipeWireTestAccess;
    /* ---- Internal cleanup ---- */
    void close_internal();
    int drain_disconnect();

    /* ---- PipeWire ---- */
    bool pw_init();
    bool pw_create_stream();
    bool pw_connect_stream();
    bool resolve_target();
    void reject_route(uint32_t code);
    bool route_verified() const;
    void invalidate_route();
    void resume_route();
    bool discard_queued_buffers();
    void fail_queue(int err);
    bool source_error(uint32_t stage);

    // Survives native teardown. The requested node ID is immutable too.
    struct Identity {
        uint32_t cookie;
        uint64_t serial;
        bool operator==(const Identity&) const = default;
    };
    std::optional<Identity> pinned_;
    bool lost_ = false;
    struct Route;
    std::unique_ptr<Route> route_;
    uint32_t route_error_ = 0;
    uint64_t route_epoch_ = 0, published_route_ = 0;
    bool loop_started_ = false;
    bool stream_connected_ = false;

    /* ---- PipeWire callbacks (static) ---- */
    static void pw_on_core_error(void* data, uint32_t id, int seq, int res, const char* message);
    static void pw_on_stream_state_changed(void* data, enum pw_stream_state old_state, enum pw_stream_state new_state, const char* error);
    static void pw_on_stream_param_changed(void* data, uint32_t id, const struct spa_pod* param);
    static void pw_on_stream_process(void* data);

    /* ---- Frame processing ---- */
    struct Format {
        uint32_t width = 0, height = 0;
        spa_video_format pixel = SPA_VIDEO_FORMAT_UNKNOWN;
        // Compare pixel interpretation and layout, not cadence or SPA padding.
        uint32_t flags = 0;
        uint64_t modifier = 0;
        uint32_t range = 0, matrix = 0, transfer = 0, primaries = 0, chroma = 0;
        uint32_t interlace = 0, views = 0;
        spa_video_multiview_mode view_mode {};
        uint32_t view_flags = 0;
        bool operator==(const Format&) const = default;
    };
    struct RawFrame {
        Image image;
        Format format;
        uint64_t generation;
    };
    enum class Wait { Idle, Waiting, Ready, Timeout, Invalidated, Disconnected, Failed, Interrupted };
    Wait wait_locked(bool negotiating);
    void change_format(Format format);
    void disconnect_stream();
    bool copy_raw_frame(const struct spa_buffer* spa_buf);
    static void tag_buffer(void* data, struct pw_buffer* buffer);

    /* PipeWire state */
    bool end_session();
    class Authorization {
    public:
        explicit Authorization(int borrowed);
        ~Authorization() { discard(); }
        Authorization(const Authorization&) = delete;
        Authorization& operator=(const Authorization&) = delete;
        bool daemon() const { return state_ == State::Daemon; }
        bool ready() const { return state_ == State::Ready; }
        int transfer();
        int discard() noexcept;
    private:
        enum class State { Daemon, Ready, Consumed, Released } state_ = State::Daemon;
        int fd_ = -1;
    } authorization_;
    int rollback_disconnect_error_ = 0; // Survives native teardown until candidate rollback.
    int rollback_close_error_ = 0; // Report separately from the primary init failure.
    uint32_t pipewire_node_id_ = 0;

    /* ---- Internal state ---- */
    std::atomic<bool> connected_ { false };

    /* PipeWire objects */
    pw_thread_loop* pw_thread_loop_ = nullptr;
    pw_context* pw_context_ = nullptr;
    pw_core* pw_core_ = nullptr;
    pw_stream* pw_stream_ = nullptr;

    /* PipeWire core hook (must outlive pw_core_add_listener) */
    spa_hook core_hook_ = { };

    /* PipeWire stream hook (embedded, must outlive pw_stream_add_listener) */
    spa_hook stream_hook_ = { };

    // Loop-owned. Never acquire capture_mutex_ from a PipeWire callback.
    Format format_;
    uint64_t generation_ = 1;
    bool terminal_ = false;
    Wait wait_ = Wait::Idle;
    std::optional<RawFrame> incoming_;

    // Capture thread only. Manager retains at most the latest published sample.
    uint64_t published_generation_ = 0;
};

MWS_NS_END
