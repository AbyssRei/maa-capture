// Original initialization and callbacks; event ordering and PipeWire are simulated.
#include "MaaUtils/Logger.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr };
enum pw_stream_state { PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, PW_STREAM_STATE_UNCONNECTED };
constexpr uint32_t PW_ID_CORE = 0, SPA_PARAM_Format = 1;
struct spa_pod { uint32_t width, height; spa_video_format format; };
static void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) {
    w = p->width; h = p->height; f = p->format;
}
struct SpaFormatInfo {};
static const SpaFormatInfo* spa_format_info(spa_video_format format) {
    static SpaFormatInfo info; return format == fake_bgr ? &info : nullptr;
}
struct pw_thread_loop { int signals = 0, waits = 0; std::function<void()> event; };
static void pw_thread_loop_signal(pw_thread_loop* loop, bool) { ++loop->signals; }
static int pw_thread_loop_timed_wait(pw_thread_loop* loop, int) {
    ++loop->waits; loop->event(); return 0;
}
struct LoopLocker { explicit LoopLocker(pw_thread_loop*) {} };
#include "pipewire_wait_extracted.inc"

#define DECLARE_PROBE(ns) \
namespace ns { \
struct PipeWireScreencap { \
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; \
    bool connected_ = false; int frame_width_ = 0, frame_height_ = 0; \
    spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; uint32_t pipewire_node_id_ = 42; \
    void close_internal() { connected_ = false; frame_width_ = frame_height_ = 0; } \
    bool pw_init() { return true; } bool pw_create_stream() { return true; } \
    bool pw_connect_stream(uint32_t) { return true; } bool init(); \
    static void pw_on_core_error(void*, uint32_t, int, int, const char*); \
    static void pw_on_stream_state_changed(void*, pw_stream_state, pw_stream_state, const char*); \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); \
}; \
}
DECLARE_PROBE(upstream_probe)
DECLARE_PROBE(local_probe)
#include "pipewire_disconnect_extracted.inc"
#include "pipewire_format_extracted.inc"
#include "pipewire_init_order_extracted.inc"

template<class T> bool check(const char* name, int order) {
    T capture;
    spa_pod format {640, 480, fake_bgr};
    capture.loop.event = [&] {
        auto on_format = [&] { T::pw_on_stream_param_changed(&capture, SPA_PARAM_Format, &format); };
        auto on_error = [&] { T::pw_on_stream_state_changed(&capture, PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, "injected"); };
        if (order == 0) on_format();
        else if (order == 1) { on_format(); on_error(); }
        else { on_error(); on_format(); }
    };
    bool result = capture.init();
    std::printf("%s order=%d init=%d connected=%d dimensions=%dx%d signals=%d waits=%d\n", name, order,
                result, capture.connected_, capture.frame_width_, capture.frame_height_, capture.loop.signals, capture.loop.waits);
    return result && capture.connected_ && capture.frame_width_ == 640 && capture.frame_height_ == 480 &&
           capture.loop.signals == 1 && capture.loop.waits == 1;
}
int main() {
    for (int i = 0; i < 3; ++i) {
        if (!check<upstream_probe::PipeWireScreencap>("upstream", i) ||
            !check<local_probe::PipeWireScreencap>("local", i)) return 1;
    }
    return 0;
}
