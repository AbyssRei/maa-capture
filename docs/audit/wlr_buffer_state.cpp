// Exact capture/check/create/close methods; allocations and Wayland are simulated.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <tuple>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogTrace Log()
#define LogError Log()
#define VAR(x) (x)
#define VAR_VOIDP(x) (x)
struct wl_buffer {};
struct wl_shm_pool {};
struct wl_shm {};
struct wl_output {};
struct zwlr_screencopy_manager_v1 {};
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
static const zwlr_screencopy_frame_v1_listener* listener = nullptr;
static void* listener_data = nullptr;
static int copies = 0, null_copies = 0;
static zwlr_screencopy_frame_v1* zwlr_screencopy_manager_v1_capture_output(
    zwlr_screencopy_manager_v1*, int, wl_output*) { return new zwlr_screencopy_frame_v1; }
static void zwlr_screencopy_frame_v1_add_listener(zwlr_screencopy_frame_v1*,
    const zwlr_screencopy_frame_v1_listener* value, void* data) { listener = value; listener_data = data; }
static void zwlr_screencopy_frame_v1_copy(zwlr_screencopy_frame_v1*, wl_buffer* buffer) {
    ++copies; if (!buffer) ++null_copies;
}
struct Client {
    bool dispatch = false, sticky_failure = false;
    int calls = 0, roundtrips = 0, fail_roundtrip = 0, failed_roundtrips = 0;
    bool connected() const { return true; }
    bool process_requests() {
        ++roundtrips;
        if (fail_roundtrip && (roundtrips == fail_roundtrip || (sticky_failure && roundtrips > fail_roundtrip))) {
            ++failed_roundtrips; return false;
        }
        if (!dispatch) return true;
        ++calls;
        zwlr_screencopy_frame_v1 frame;
        if (calls == 1) listener->buffer(listener_data, &frame, 1, 4, 4, 16);
        else if (calls == 2) listener->failed(listener_data, &frame);
        return calls <= 2;
    }
};
static bool allocation_succeeds = true;
static int memfd_created = 0, pools_created = 0, buffers_created = 0;
static bool inject_pool_failure = false, inject_buffer_failure = false;
static int buffer_create_with_null_pool = 0;
struct MemfdBuffer {
    bool ok;
    MemfdBuffer(int, int, int) : ok(allocation_succeeds) { ++memfd_created; }
    bool available() const { return ok; }
    int fd() const { return 5; }
    int size() const { return 1024; }
    void* ptr() const { return nullptr; }
};
static wl_shm_pool* wl_shm_create_pool(wl_shm*, int, int) {
    ++pools_created; return inject_pool_failure ? nullptr : new wl_shm_pool;
}
static wl_buffer* wl_shm_pool_create_buffer(wl_shm_pool* pool, int, int, int, int, int) {
    ++buffers_created;
    if (!pool) ++buffer_create_with_null_pool;
    return (!pool || inject_buffer_failure) ? nullptr : new wl_buffer;
}
enum { WL_SHM_FORMAT_XBGR8888, WL_SHM_FORMAT_ABGR8888, WL_SHM_FORMAT_ARGB8888,
       WL_SHM_FORMAT_XRGB8888, WL_SHM_FORMAT_RGB888, WL_SHM_FORMAT_BGR888 };
enum { ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT = 1 };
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
    std::unique_ptr<wl_shm> shm_ = std::make_unique<wl_shm>(); \
    std::unique_ptr<zwlr_screencopy_manager_v1> screencopy_manager_ = std::make_unique<zwlr_screencopy_manager_v1>(); \
    std::unique_ptr<wl_output> output_ = std::make_unique<wl_output>(); \
    std::unique_ptr<MemfdBuffer> buffer_; std::unique_ptr<wl_buffer> buffer_obj_; \
    std::unique_ptr<wl_shm_pool> shm_pool_; \
    bool capture_waiting_ = false, capture_successful_ = false; \
    uint32_t frame_flags_ = 0; int error_ = 0, method_ = 0; \
    int buffer_width_ = 0, buffer_height_ = 0, buffer_format_ = 0, buffer_stride_ = 0; \
    bool check_buffer(int, int, int, int) const; \
    bool create_buffer(int, int, int, int); bool close_buffer(); \
    METHOD; \
}; }
DECLARE_CAPTURE(upstream, bool screencap(cv::Mat& image))
DECLARE_CAPTURE(local, std::optional<Image> capture_image())
#include "wlr_buffer_state_extracted.inc"
#include "wlr_wait_extracted.inc"

template<class Capture, class Invoke> bool run(const char* name, bool induce_failure, Invoke invoke) {
    Capture capture;
    allocation_succeeds = true;
    bool first = capture.create_buffer(1, 4, 4, 16);
    bool initial_reuse = capture.check_buffer(1, 4, 4, 16);
    allocation_succeeds = !induce_failure;
    bool change = induce_failure ? capture.create_buffer(2, 4, 4, 16) : false;
    bool invalid_reuse = capture.check_buffer(1, 4, 4, 16);
    bool available = capture.buffer_ && capture.buffer_->available();
    bool proxy = bool(capture.buffer_obj_);
    copies = null_copies = 0;
    capture.client_->dispatch = true;
    bool result = invoke(capture);
    std::printf("%s failure=%d initial=%d initial_reuse=%d change=%d old_format_reuse=%d buffer_available=%d proxy_present=%d copies=%d null_copies=%d result=%d\n",
                name, induce_failure, first, initial_reuse, change, invalid_reuse, available, proxy, copies, null_copies, result);
    return first && initial_reuse && !change && invalid_reuse && available == !induce_failure &&
           proxy == !induce_failure && copies == 1 && null_copies == int(induce_failure) && !result;
}
template<class Capture> bool run_close_failure(const char* name, int failure_mode) {
    Capture capture;
    allocation_succeeds = true;
    memfd_created = pools_created = buffers_created = 0;
    if (!capture.create_buffer(1, 4, 4, 16)) return false;
    if (failure_mode) capture.client_->fail_roundtrip = capture.client_->roundtrips + 1;
    capture.client_->sticky_failure = failure_mode == 2;
    const bool replacement = capture.create_buffer(2, 4, 4, 16);
    const bool reusable = capture.check_buffer(2, 4, 4, 16);
    std::printf("%s close_failure_mode=%d replacement=%d reusable=%d failures=%d created_memfd=%d pools=%d buffers=%d\n",
                name, failure_mode, replacement, reusable, capture.client_->failed_roundtrips,
                memfd_created, pools_created, buffers_created);
    return replacement == (failure_mode != 2) && reusable && capture.client_->failed_roundtrips == failure_mode &&
           memfd_created == 2 && pools_created == 2 && buffers_created == 2;
}
template<class Capture, class Invoke> bool run_proxy_failure(const char* name, bool pool_failure, Invoke invoke) {
    Capture capture;
    allocation_succeeds = true;
    inject_pool_failure = pool_failure;
    inject_buffer_failure = !pool_failure;
    buffer_create_with_null_pool = copies = null_copies = 0;
    const bool created = capture.create_buffer(1, 4, 4, 16);
    const bool reusable = capture.check_buffer(1, 4, 4, 16);
    const bool pool_present = bool(capture.shm_pool_);
    const bool buffer_present = bool(capture.buffer_obj_);
    capture.client_->dispatch = true;
    const bool result = invoke(capture);
    inject_pool_failure = inject_buffer_failure = false;
    std::printf("%s pool_failure=%d create=%d reuse=%d pool=%d buffer=%d null_pool_calls=%d null_copies=%d result=%d\n",
                name, pool_failure, created, reusable, pool_present, buffer_present,
                buffer_create_with_null_pool, null_copies, result);
    return created && reusable && pool_present == !pool_failure && !buffer_present &&
           buffer_create_with_null_pool == int(pool_failure) && copies == 1 && null_copies == 1 && !result;
}
int main() {
    for (bool failure : {false, true}) {
        if (!run<upstream::WlrScreencap>("upstream", failure, [](auto& c) { cv::Mat image; return c.screencap(image); }) ||
            !run<local::WlrScreencap>("local", failure, [](auto& c) { return c.capture_image().has_value(); })) return 1;
    }
    for (int mode : {0, 1, 2}) {
        if (!run_close_failure<upstream::WlrScreencap>("upstream", mode) ||
            !run_close_failure<local::WlrScreencap>("local", mode)) return 2;
    }
    for (bool pool_failure : {false, true}) {
        if (!run_proxy_failure<upstream::WlrScreencap>("upstream", pool_failure,
                [](auto& c) { cv::Mat image; return c.screencap(image); }) ||
            !run_proxy_failure<local::WlrScreencap>("local", pool_failure,
                [](auto& c) { return c.capture_image().has_value(); })) return 3;
    }
    return 0;
}
