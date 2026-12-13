// Executes the exact helper, frame-wait, and capture functions; PipeWire and
// upstream Mat are substitutes, with one preloaded synthetic BGR sample.
#include "maa-capture/Image.hpp"
#include "MaaUtils/Logger.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>

using mws::Image;
struct pw_thread_loop { int calls = 0; };
static int pw_thread_loop_timed_wait(pw_thread_loop* loop, int) { ++loop->calls; return -EIO; }
static int pw_stream_set_active(void*, bool) { return 0; }
struct LoopLocker { explicit LoopLocker(pw_thread_loop*) {} void unlock() {} };
enum spa_video_format { fake_bgr };
using mws::ColorConversionCode;
using mws::COLOR_NONE;
struct SpaFormatInfo { int cv_conversion = -1; ColorConversionCode conversion = mws::COLOR_NONE; };
static const SpaFormatInfo* spa_format_info(spa_video_format) { static SpaFormatInfo result; return &result; }
namespace cv {
struct Mat {
    Image image;
    unsigned char* data = nullptr;
    bool empty() const { return image.empty(); }
};
inline void cvtColor(const Mat&, Mat&, int) {}
}
#include "pipewire_wait_extracted.inc"
namespace upstream_probe {
struct PipeWireScreencap {
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; void* pw_stream_ = nullptr;
    bool connected_ = true, frame_wanted_ = false;
    int frame_timeout_count_ = 0;
    cv::Mat latest_frame_; spa_video_format frame_format_ = fake_bgr;
    bool wait_for_frame_locked(int);
    bool screencap(cv::Mat&);
};
}
namespace local_probe {
struct PipeWireScreencap {
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; void* pw_stream_ = nullptr;
    bool connected_ = true, frame_wanted_ = false;
    int frame_timeout_count_ = 0;
    Image latest_frame_; spa_video_format frame_format_ = fake_bgr;
    bool init() { return false; }
    bool wait_for_frame_locked(int);
    std::optional<Image> capture_image();
};
}
#include "pipewire_frame_wait_extracted.inc"
#include "pipewire_reconnect_extracted.inc"

int main() {
    upstream_probe::PipeWireScreencap upper; local_probe::PipeWireScreencap local;
    upper.latest_frame_.image = Image(1, 1, 3); upper.latest_frame_.data = upper.latest_frame_.image.data;
    local.latest_frame_ = Image(1, 1, 3);
    std::memset(upper.latest_frame_.data, 0x51, 3);
    std::memset(local.latest_frame_.data, 0x51, 3);
    for (int attempt = 1; attempt <= 4; ++attempt) {
        cv::Mat u; bool upper_ok = upper.screencap(u);
        auto l = local.capture_image();
        std::printf("attempt=%d upper_success=%d local_success=%d upper_timeouts=%d local_timeouts=%d\n",
                    attempt, upper_ok, l.has_value(), upper.frame_timeout_count_, local.frame_timeout_count_);
        if (upper_ok != (attempt <= 3) || l.has_value() != (attempt <= 3)) return 1;
        if (attempt <= 3 && (u.data[0] != 0x51 || l->data[0] != 0x51)) return 2;
        if (upper.frame_wanted_ || local.frame_wanted_ || upper.loop.calls != attempt || local.loop.calls != attempt) return 3;
    }
    upstream_probe::PipeWireScreencap no_upper; local_probe::PipeWireScreencap no_local;
    cv::Mat empty;
    if (no_upper.screencap(empty) || no_local.capture_image()) return 4;
    std::puts("Injected -EIO: three old frames accepted with a cache; empty cache fails immediately");
    return 0;
}
