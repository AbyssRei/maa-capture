// Exact extracted capture functions, real local Image; Wayland and upstream Mat are substitutes.
#include "maa-capture/Image.hpp"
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
static zwlr_screencopy_frame_v1* zwlr_screencopy_manager_v1_capture_output(
    zwlr_screencopy_manager_v1*, int, wl_output*) { return new zwlr_screencopy_frame_v1; }
static void zwlr_screencopy_frame_v1_add_listener(zwlr_screencopy_frame_v1*,
    const zwlr_screencopy_frame_v1_listener* l, void* data) { listener = l; listener_data = data; }
static void zwlr_screencopy_frame_v1_copy(zwlr_screencopy_frame_v1*, wl_buffer*) {}

struct Client {
    uint32_t flags = 0, stride = 6, format = WL_SHM_FORMAT_RGB888;
    bool connected() const { return true; }
    bool process_requests() {
        zwlr_screencopy_frame_v1 frame;
        listener->buffer(listener_data, &frame, format, 2, 2, stride);
        listener->flags(listener_data, &frame, flags);
        listener->ready(listener_data, &frame, 0, 0, 0);
        return true;
    }
};
struct Mem { uint8_t bytes[16]{}; void* ptr() { return bytes; } };
using mws::Image;
using mws::ColorConversionCode;
using mws::COLOR_NONE;
using mws::COLOR_RGBA2BGR;
using mws::COLOR_BGRA2BGR;
using mws::COLOR_RGB2BGR;
using mws::cvt_color;
namespace cv {
enum { COLOR_RGBA2BGR, COLOR_BGRA2BGR, COLOR_RGB2BGR };
struct Mat {
    Image image;
    Mat() = default;
    Mat(int h, int w, int channels, void* data) : image(Image::wrap(h, w, channels, data, w * channels)) {}
    void copyTo(Mat& out) const { out.image = image.clone(); }
};
void cvtColor(Mat& input, Mat& out, int code) {
    auto converted = code == COLOR_RGBA2BGR ? mws::COLOR_RGBA2BGR :
        code == COLOR_BGRA2BGR ? mws::COLOR_BGRA2BGR : mws::COLOR_RGB2BGR;
    mws::cvt_color(input.image, out.image, converted);
}
}
#define CV_8UC3 3
#define CV_8UC4 4
enum { MAA_WS_UNSUPPORTED_GEOMETRY = 1, MAA_WS_STAGE_CAPTURE = 2 };
int capture_error(int code, int, const char*, int) { return code; }

#define DECLARE_CAPTURE(NS, METHOD) namespace NS { \
struct WlrScreencap { \
    std::shared_ptr<Client> client_ = std::make_shared<Client>(); \
    std::unique_ptr<zwlr_screencopy_manager_v1> screencopy_manager_ = std::make_unique<zwlr_screencopy_manager_v1>(); \
    std::unique_ptr<wl_output> output_ = std::make_unique<wl_output>(); \
    std::unique_ptr<wl_buffer> buffer_obj_ = std::make_unique<wl_buffer>(); \
    std::unique_ptr<Mem> buffer_ = std::make_unique<Mem>(); \
    bool capture_waiting_ = false, capture_successful_ = false; \
    int buffer_format_ = WL_SHM_FORMAT_RGB888, buffer_height_ = 2, buffer_width_ = 2, buffer_stride_ = 6; \
    uint32_t frame_flags_ = 0; int error_ = 0, method_ = 0; \
    bool check_buffer(int, int, int, int) const { return true; } \
    bool create_buffer(int, int, int, int) { return false; } \
    METHOD; \
}; }
DECLARE_CAPTURE(upstream, bool screencap(cv::Mat& image))
DECLARE_CAPTURE(local, std::optional<Image> capture_image())
#include "wlr_wait_extracted.inc"

static bool check(uint32_t stride, uint32_t flags, const uint8_t* expected_up, const uint8_t* expected_local, bool accepted, int expected_error = MAA_WS_UNSUPPORTED_GEOMETRY) {
    upstream::WlrScreencap u; local::WlrScreencap l;
    const uint8_t padded[] = {1,2,3,4,5,6,201,202,11,12,13,14,15,16,203,204};
    const uint8_t packed[] = {1,2,3,4,5,6,11,12,13,14,15,16};
    auto bytes = stride == 8 ? padded : packed;
    const auto fixture_size = stride == 8 ? sizeof(padded) : sizeof(packed);
    std::memcpy(u.buffer_->bytes, bytes, fixture_size);
    std::memcpy(l.buffer_->bytes, bytes, fixture_size);
    u.client_->stride = l.client_->stride = stride;
    u.buffer_stride_ = l.buffer_stride_ = stride;
    u.client_->flags = l.client_->flags = flags;
    cv::Mat upstream_image;
    bool upstream_ok = u.screencap(upstream_image);
    auto local_image = l.capture_image();
    bool ok = upstream_ok && bool(local_image) == accepted &&
        std::memcmp(upstream_image.image.data, expected_up, 12) == 0;
    if (accepted) ok = ok && std::memcmp(local_image->data, expected_local, 12) == 0;
    else ok = ok && l.error_ == expected_error;
    std::cout << "stride=" << stride << " flags=" << flags << " upstream=" << upstream_ok
              << " local=" << bool(local_image) << " " << (ok ? "PASS" : "FAIL") << '\n';
    return ok;
}
static bool check_format(int format, bool four_channels, bool swapped) {
    upstream::WlrScreencap u; local::WlrScreencap l;
    uint8_t input[16]; for (int i = 0; i < 16; ++i) input[i] = uint8_t(i + 1);
    std::memcpy(u.buffer_->bytes, input, sizeof(input)); std::memcpy(l.buffer_->bytes, input, sizeof(input));
    u.buffer_format_ = l.buffer_format_ = format;
    u.client_->format = l.client_->format = format;
    u.buffer_stride_ = l.buffer_stride_ = four_channels ? 8 : 6;
    u.client_->stride = l.client_->stride = four_channels ? 8 : 6;
    uint8_t expected[12];
    for (int i = 0; i < 4; ++i) {
        const int offset = i * (four_channels ? 4 : 3);
        expected[3*i] = input[offset + (swapped ? 2 : 0)];
        expected[3*i+1] = input[offset+1];
        expected[3*i+2] = input[offset + (swapped ? 0 : 2)];
    }
    cv::Mat upper; bool upper_ok = u.screencap(upper); auto local_image = l.capture_image();
    const bool ok = upper_ok && local_image && !std::memcmp(upper.image.data, expected, sizeof(expected)) &&
        !std::memcmp(local_image->data, expected, sizeof(expected));
    std::cout << "format=" << format << " four=" << four_channels << " swapped=" << swapped << " " << (ok ? "PASS" : "FAIL") << '\n';
    return ok;
}
int main() {
    const uint8_t packed[] = {1,2,3,4,5,6,11,12,13,14,15,16};
    const uint8_t upstream_padded[] = {1,2,3,4,5,6,201,202,11,12,13,14};
    const uint8_t flipped[] = {11,12,13,14,15,16,1,2,3,4,5,6};
    bool ok = check(6, 0, packed, packed, true) && check(8, 0, upstream_padded, packed, true)
        && check(6, 1, packed, flipped, true) && check(6, 2, packed, nullptr, false)
        && check(3, 0, packed, nullptr, false, 0)
        && check_format(WL_SHM_FORMAT_XBGR8888, true, true)
        && check_format(WL_SHM_FORMAT_ABGR8888, true, true)
        && check_format(WL_SHM_FORMAT_ARGB8888, true, false)
        && check_format(WL_SHM_FORMAT_XRGB8888, true, false)
        && check_format(WL_SHM_FORMAT_RGB888, false, false)
        && check_format(WL_SHM_FORMAT_BGR888, false, true);
    return ok ? 0 : 1;
}
