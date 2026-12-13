// Original callback, wait and capture methods with a simulated PipeWire loop.
#include "maa-capture/Image.hpp"
#include "MaaUtils/Logger.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <new>
#include <optional>
#include <thread>
#include <utility>

using mws::Image;
using mws::ColorConversionCode;
using mws::COLOR_NONE;
enum spa_video_format { fake_bgr };
enum pw_stream_state { PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, PW_STREAM_STATE_UNCONNECTED };
constexpr uint32_t PW_ID_CORE = 0;
struct pw_thread_loop { int calls = 0, signals = 0; std::function<void()> event; };
static void pw_thread_loop_signal(pw_thread_loop* loop, bool) { ++loop->signals; }
static int pw_thread_loop_timed_wait(pw_thread_loop* loop, int seconds) {
    ++loop->calls;
    const int old_signals = loop->signals;
    if (loop->calls == 1 && loop->event) loop->event();
    if (loop->signals != old_signals) return 0;
    // Models a loop that does not otherwise signal; it is not real PipeWire.
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    return ETIMEDOUT;
}
struct LoopLocker { explicit LoopLocker(pw_thread_loop*) {} void unlock() {} };
static int pw_stream_set_active(void*, bool) { return 0; }
struct spa_buffer { int n_datas = 1; };
struct pw_buffer { spa_buffer* buffer = nullptr; };
struct FakeStream { spa_buffer data; pw_buffer buffer {&data}; bool pending = true; int queued = 0; };
static pw_buffer* pw_stream_dequeue_buffer(void* handle) {
    auto* stream = static_cast<FakeStream*>(handle);
    if (!stream->pending) return nullptr;
    stream->pending = false; return &stream->buffer;
}
static int pw_stream_queue_buffer(void* handle, pw_buffer*) { ++static_cast<FakeStream*>(handle)->queued; return 0; }
struct SpaFormatInfo { int cv_conversion = -1; ColorConversionCode conversion = COLOR_NONE; };
static const SpaFormatInfo* spa_format_info(spa_video_format) { static SpaFormatInfo result; return &result; }
namespace cv {
struct Mat { Image image; unsigned char* data = nullptr; bool empty() const { return image.empty(); } };
inline void cvtColor(const Mat&, Mat&, int) {}
}
#include "pipewire_wait_extracted.inc"
namespace upstream_probe {
struct PipeWireScreencap {
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; FakeStream stream; void* pw_stream_ = &stream;
    bool connected_ = true, frame_wanted_ = false; int frame_timeout_count_ = 0;
    int copy_mode = 0;
    cv::Mat latest_frame_; spa_video_format frame_format_ = fake_bgr;
    static void pw_on_core_error(void*, uint32_t, int, int, const char*);
    static void pw_on_stream_state_changed(void*, pw_stream_state, pw_stream_state, const char*);
    static void pw_on_stream_process(void*);
    bool copy_raw_frame(const spa_buffer*) { if (copy_mode == 2) throw std::bad_alloc(); if (copy_mode == 1) return false; latest_frame_.data[0] = 0x77; return true; }
    bool wait_for_frame_locked(int); bool screencap(cv::Mat&);
};
}
namespace local_probe {
struct PipeWireScreencap {
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; FakeStream stream; void* pw_stream_ = &stream;
    bool connected_ = true, frame_wanted_ = false; int frame_timeout_count_ = 0;
    int copy_mode = 0;
    Image latest_frame_; spa_video_format frame_format_ = fake_bgr;
    static void pw_on_core_error(void*, uint32_t, int, int, const char*);
    static void pw_on_stream_state_changed(void*, pw_stream_state, pw_stream_state, const char*);
    static void pw_on_stream_process(void*);
    bool copy_raw_frame(const spa_buffer*) { if (copy_mode == 2) throw std::bad_alloc(); if (copy_mode == 1) return false; latest_frame_.data[0] = 0x77; return true; }
    bool init() { return false; }
    bool wait_for_frame_locked(int); std::optional<Image> capture_image();
};
}
#include "pipewire_disconnect_extracted.inc"
#include "pipewire_process_extracted.inc"
#include "pipewire_frame_wait_extracted.inc"
#include "pipewire_reconnect_extracted.inc"

void seed(upstream_probe::PipeWireScreencap& capture) {
    capture.latest_frame_.image = Image(1, 1, 3);
    capture.latest_frame_.data = capture.latest_frame_.image.data;
    std::memset(capture.latest_frame_.data, 0x51, 3);
}
void seed(local_probe::PipeWireScreencap& capture) {
    capture.latest_frame_ = Image(1, 1, 3);
    std::memset(capture.latest_frame_.data, 0x51, 3);
}
template<class T> bool inspect_events(const char* name) {
    for (int variant = 0; variant < 3; ++variant) {
        T capture; capture.frame_wanted_ = true;
        if (variant == 0) T::pw_on_core_error(&capture, PW_ID_CORE, 0, -EPIPE, "test");
        else T::pw_on_stream_state_changed(&capture, PW_STREAM_STATE_STREAMING,
            variant == 1 ? PW_STREAM_STATE_ERROR : PW_STREAM_STATE_UNCONNECTED, "test");
        std::printf("%s event=%d connected=%d waiting=%d signals=%d\n", name, variant,
                    capture.connected_, capture.frame_wanted_, capture.loop.signals);
        if (capture.connected_ || !capture.frame_wanted_ || capture.loop.signals) return false;
    }
    return true;
}
template<class T, class Invoke> bool wait_disconnect(const char* name, Invoke invoke) {
    T capture;
    seed(capture);
    capture.loop.event = [&] { T::pw_on_stream_state_changed(&capture, PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, "test"); };
    const auto start = std::chrono::steady_clock::now();
    bool success = invoke(capture);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s capture_success=%d connected=%d wait_calls=%d signals=%d elapsed_ms=%lld\n",
        name, success, capture.connected_, capture.loop.calls, capture.loop.signals, static_cast<long long>(ms));
    return !success && !capture.connected_ && capture.loop.calls >= 1 && capture.loop.signals == 0 &&
           capture.frame_timeout_count_ == 0 && ms >= 2500;
}
template<class T, class Invoke> bool disconnect_then_frame(const char* name, Invoke invoke) {
    T capture; seed(capture);
    capture.loop.event = [&] {
        T::pw_on_stream_state_changed(&capture, PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, "test");
        T::pw_on_stream_process(&capture);
    };
    auto result = invoke(capture);
    std::printf("%s error_then_process success=%d connected=%d signals=%d returned_buffer=%d pixel=0x%02x\n",
        name, result.first, capture.connected_, capture.loop.signals, capture.stream.queued, result.second);
    return result.first && result.second == 0x77 && !capture.connected_ && capture.loop.signals == 1 && capture.stream.queued == 1;
}
template<class T> bool process_copy_failure(const char* name) {
    for (int mode = 0; mode < 3; ++mode) {
        T capture; seed(capture); capture.frame_wanted_ = true; capture.copy_mode = mode;
        bool threw = false;
        try { T::pw_on_stream_process(&capture); }
        catch (const std::bad_alloc&) { threw = true; }
        std::printf("%s copy_mode=%d threw=%d returned_buffer=%d waiting=%d signals=%d\n", name, mode, threw,
            capture.stream.queued, capture.frame_wanted_, capture.loop.signals);
        if (mode == 0 && (threw || capture.stream.queued != 1 || capture.frame_wanted_ || capture.loop.signals != 1)) return false;
        if (mode == 1 && (threw || capture.stream.queued != 1 || !capture.frame_wanted_ || capture.loop.signals != 0)) return false;
        if (mode == 2 && (!threw || capture.stream.queued != 0 || !capture.frame_wanted_ || capture.loop.signals != 0)) return false;
    }
    return true;
}
int main() {
    if (!inspect_events<upstream_probe::PipeWireScreencap>("upstream") ||
        !inspect_events<local_probe::PipeWireScreencap>("local")) return 1;
    if (!wait_disconnect<upstream_probe::PipeWireScreencap>("upstream", [](auto& c) { cv::Mat image; return c.screencap(image); }) ||
        !wait_disconnect<local_probe::PipeWireScreencap>("local", [](auto& c) { return c.capture_image().has_value(); })) return 2;
    if (!disconnect_then_frame<upstream_probe::PipeWireScreencap>("upstream", [](auto& c) {
            cv::Mat image; bool ok = c.screencap(image); return std::pair{ok, ok ? int(image.data[0]) : 0}; }) ||
        !disconnect_then_frame<local_probe::PipeWireScreencap>("local", [](auto& c) {
            auto image = c.capture_image(); return std::pair{image.has_value(), image ? int(image->data[0]) : 0}; })) return 3;
    if (!process_copy_failure<upstream_probe::PipeWireScreencap>("upstream") ||
        !process_copy_failure<local_probe::PipeWireScreencap>("local")) return 4;
    return 0;
}
