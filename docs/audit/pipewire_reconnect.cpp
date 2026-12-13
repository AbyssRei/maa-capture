#include "MaaUtils/Logger.h"
#include <cstdio>
#include <optional>
#include <utility>

// These are API boundary and image shims, not PipeWire or OpenCV.
enum spa_video_format { fake_bgr };
struct Image { bool empty() const { return false; } };
namespace cv { struct Mat { bool empty() const { return false; } }; inline void cvtColor(const Mat&, Mat&, int) {} }
enum ColorConversionCode { COLOR_NONE };
struct SpaFormatInfo { int cv_conversion = -1; ColorConversionCode conversion = COLOR_NONE; };
static const SpaFormatInfo* spa_format_info(spa_video_format) { static SpaFormatInfo value; return &value; }
static void cvt_color(const Image&, Image&, ColorConversionCode) {}
struct LoopLocker { explicit LoopLocker(void*) {} void unlock() {} };
struct FakeStream { bool active = true, fail = false; int calls = 0; };
static int pw_stream_set_active(void* handle, bool active) {
    if (!handle) return 0;
    auto* stream = static_cast<FakeStream*>(handle); ++stream->calls;
    if (stream->fail) return -5;
    stream->active = active; return 0;
}

namespace upstream_probe {
struct PipeWireScreencap {
    bool connected_ = false;
    bool init_result = false, wait_result = true;
    int init_calls = 0, wait_calls = 0, frame_timeout_count_ = 0;
    void* pw_thread_loop_ = nullptr;
    void* pw_stream_ = nullptr;
    cv::Mat latest_frame_;
    spa_video_format frame_format_ = fake_bgr;
    bool init() { ++init_calls; connected_ = init_result; return init_result; }
    bool wait_for_frame_locked(int) { ++wait_calls; return wait_result; }
    void inactive(); bool screencap(cv::Mat&);
};
}
namespace local_probe {
struct PipeWireScreencap {
    bool connected_ = false;
    bool init_result = false, wait_result = true;
    int init_calls = 0, wait_calls = 0, frame_timeout_count_ = 0;
    void* pw_thread_loop_ = nullptr;
    void* pw_stream_ = nullptr;
    Image latest_frame_;
    spa_video_format frame_format_ = fake_bgr;
    bool init() { ++init_calls; connected_ = init_result; return init_result; }
    bool wait_for_frame_locked(int) { ++wait_calls; return wait_result; }
    void inactive(); std::optional<Image> capture_image();
};
}
#include "pipewire_reconnect_extracted.inc"
#include "pipewire_inactive_extracted.inc"

template<class T, class Capture> bool active_failure(const char* name, Capture capture) {
    T unit; FakeStream stream; unit.connected_ = true; unit.pw_thread_loop_ = &unit; unit.pw_stream_ = &stream;
    unit.frame_timeout_count_ = 2; stream.fail = true;
    unit.inactive();
    if (!stream.active || stream.calls != 1 || unit.frame_timeout_count_ != 0 || !unit.connected_) return false;
    stream.active = false; unit.wait_result = false;
    const bool replay = capture(unit);
    std::printf("%s set_active failure: after inactive still_active=1; activate failure still_inactive=%d wait=%d replay=%d connected=%d\n",
        name, !stream.active, unit.wait_calls, replay, unit.connected_);
    if (stream.active || stream.calls != 2 || unit.wait_calls != 1 || !replay || !unit.connected_ || unit.frame_timeout_count_ != 1) return false;
    stream.fail = false; unit.inactive();
    unit.wait_result = true;
    if (!capture(unit) || !stream.active || stream.calls != 4) return false;
    return true;
}

int main() {
    upstream_probe::PipeWireScreencap upstream;
    local_probe::PipeWireScreencap local;
    cv::Mat image;
    if (upstream.screencap(image) || upstream.init_calls || upstream.wait_calls) return 1;
    if (local.capture_image() || local.init_calls != 1 || local.wait_calls) return 2;
    upstream.init_result = local.init_result = true;
    if (!local.capture_image() || local.init_calls != 2 || local.wait_calls != 1) return 3;
    if (upstream.screencap(image) || upstream.init_calls) return 4;
    if (!upstream.init() || !upstream.screencap(image) || upstream.init_calls != 1 || upstream.wait_calls != 1) return 5;
    std::puts("Disconnected: local capture tries init; upstream capture fails until explicit init");
    if (!active_failure<upstream_probe::PipeWireScreencap>("upstream", [](auto& u) { cv::Mat out; return u.screencap(out); }) ||
        !active_failure<local_probe::PipeWireScreencap>("local", [](auto& u) { return bool(u.capture_image()); })) return 6;
}
