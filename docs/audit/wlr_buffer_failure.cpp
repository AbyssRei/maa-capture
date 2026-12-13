// Exercises the exact extracted capture functions with a simulated Wayland peer.
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <tuple>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogTrace Log()
#define LogError Log()
#define VAR(x) (x)
enum { WL_SHM_FORMAT_XBGR8888, WL_SHM_FORMAT_ABGR8888, WL_SHM_FORMAT_ARGB8888,
       WL_SHM_FORMAT_XRGB8888, WL_SHM_FORMAT_RGB888, WL_SHM_FORMAT_BGR888 };
enum { ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT = 1 };
struct zwlr_screencopy_manager_v1 {};
struct wl_output {};
struct wl_buffer {};
struct zwlr_screencopy_frame_v1 {};
struct zwlr_screencopy_frame_v1_listener {
    void (*buffer)(void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t, uint32_t);
    void (*flags)(void*, zwlr_screencopy_frame_v1*, uint32_t);
    void (*ready)(void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t);
    void (*failed)(void*, zwlr_screencopy_frame_v1*);
    void (*damage)(void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t, uint32_t);
    void (*linux_dmabuf)(void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t);
    void (*buffer_done)(void*, zwlr_screencopy_frame_v1*);
};
static const zwlr_screencopy_frame_v1_listener* listener;
static void* listener_data;
static int copies, null_frame_listener_calls;
static bool inject_null_capture = false, inject_listener_failure = false;
static zwlr_screencopy_frame_v1* zwlr_screencopy_manager_v1_capture_output(
    zwlr_screencopy_manager_v1*, int, wl_output*) {
    return inject_null_capture ? nullptr : new zwlr_screencopy_frame_v1;
}
static int zwlr_screencopy_frame_v1_add_listener(zwlr_screencopy_frame_v1* frame,
    const zwlr_screencopy_frame_v1_listener* l, void* data) {
    if (!frame) ++null_frame_listener_calls;
    if (!frame || inject_listener_failure) { listener = nullptr; return -1; }
    listener = l; listener_data = data; return 0;
}
static void zwlr_screencopy_frame_v1_copy(zwlr_screencopy_frame_v1*, wl_buffer*) { ++copies; }

// First dispatch emits a buffer event. Later dispatches remain silent, or emit
// a failure event as a control. A fourth dispatch simulates a transport error.
struct Client {
    int calls = 0;
    bool send_failed = false;
    bool connected() const { return true; }
    bool process_requests() {
        ++calls;
        if (!listener) return false; // End the test without calling a null listener.
        zwlr_screencopy_frame_v1 frame;
        if (calls == 1) listener->buffer(listener_data, &frame, 0, 4, 4, 16);
        if (calls == 2 && send_failed) listener->failed(listener_data, &frame);
        return calls < 4;
    }
};
struct Mem { void* ptr() { return nullptr; } };
namespace cv {
enum { COLOR_RGBA2BGR, COLOR_BGRA2BGR, COLOR_RGB2BGR };
struct Mat { Mat() = default; Mat(int, int, int, void*) {} void copyTo(Mat&) {} };
void cvtColor(Mat&, Mat&, int) {}
}
#define CV_8UC3 3
#define CV_8UC4 4
enum ColorConversionCode { COLOR_NONE, COLOR_RGBA2BGR, COLOR_BGRA2BGR, COLOR_RGB2BGR };
struct Image {
    int rows = 0, cols = 0; unsigned char* data = nullptr; size_t step = 0;
    Image() = default; Image(int, int, int) {}
    static Image wrap(int, int, int, void*, size_t) { return {}; }
    bool empty() const { return true; }
    Image clone() const { return {}; }
};
void cvt_color(Image&, Image&, ColorConversionCode) {}
enum { MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE };
int capture_error(int, int, const char*, int) { return 0; }

#define DECLARE_CAPTURE(NS, METHOD) namespace NS { \
struct WlrScreencap { \
    std::shared_ptr<Client> client_ = std::make_shared<Client>(); \
    std::unique_ptr<zwlr_screencopy_manager_v1> screencopy_manager_ = std::make_unique<zwlr_screencopy_manager_v1>(); \
    std::unique_ptr<wl_output> output_ = std::make_unique<wl_output>(); \
    std::unique_ptr<wl_buffer> buffer_obj_ = std::make_unique<wl_buffer>(); \
    std::unique_ptr<Mem> buffer_ = std::make_unique<Mem>(); \
    bool capture_waiting_ = false, capture_successful_ = false, create_ok = false; \
    int buffer_format_ = 0, buffer_height_ = 0, buffer_width_ = 0, buffer_stride_ = 0; \
    uint32_t frame_flags_ = 0; int error_ = 0, method_ = 0; \
    bool check_buffer(int, int, int, int) const { return false; } \
    bool create_buffer(int, int, int, int) { return create_ok; } \
    METHOD; \
}; }
DECLARE_CAPTURE(upstream, bool screencap(cv::Mat& image))
DECLARE_CAPTURE(local, std::optional<Image> capture_image())
#include "wlr_wait_extracted.inc"

template<class Capture, class Invoke> bool run(const char* name, bool create_ok, bool send_failed, Invoke invoke) {
    Capture capture;
    capture.create_ok = create_ok;
    capture.client_->send_failed = send_failed;
    copies = 0;
    bool result = invoke(capture);
    int expected_calls = send_failed ? 2 : 4;
    bool ok = !result && capture.client_->calls == expected_calls && copies == int(create_ok)
              && capture.capture_waiting_ == !send_failed;
    std::cout << name << " create=" << create_ok << " failed_event=" << send_failed
              << " dispatches=" << capture.client_->calls << " copies=" << copies
              << " waiting=" << capture.capture_waiting_ << " " << (ok ? "PASS" : "FAIL") << '\n';
    return ok;
}
template<class Capture, class Invoke> bool run_registration_failure(const char* name, bool null_capture, Invoke invoke) {
    Capture capture;
    inject_null_capture = null_capture;
    inject_listener_failure = !null_capture;
    listener = nullptr;
    null_frame_listener_calls = 0;
    const bool result = invoke(capture);
    inject_null_capture = inject_listener_failure = false;
    const bool ok = !result && capture.client_->calls == 1 && capture.capture_waiting_ &&
                    null_frame_listener_calls == int(null_capture);
    std::cout << name << " null_frame=" << null_capture << " listener_failed=1 dispatches="
              << capture.client_->calls << " null_listener_args=" << null_frame_listener_calls
              << " waiting=" << capture.capture_waiting_ << " " << (ok ? "PASS" : "FAIL") << '\n';
    return ok;
}
int main() {
    bool ok = true;
    for (bool send_failed : {false, true}) for (bool create_ok : {false, true}) {
        ok &= run<upstream::WlrScreencap>("upstream", create_ok, send_failed,
            [](auto& c) { cv::Mat image; return c.screencap(image); });
        ok &= run<local::WlrScreencap>("local", create_ok, send_failed,
            [](auto& c) { return c.capture_image().has_value(); });
    }
    for (bool null_capture : {false, true}) {
        ok &= run_registration_failure<upstream::WlrScreencap>("upstream", null_capture,
            [](auto& c) { cv::Mat image; return c.screencap(image); });
        ok &= run_registration_failure<local::WlrScreencap>("local", null_capture,
            [](auto& c) { return c.capture_image().has_value(); });
    }
    return ok ? 0 : 1;
}
