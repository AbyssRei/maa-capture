// Runs the original reader and writer with a synchronized fake Mat/resize.
// The fake records overlap without unsynchronized access to real Mat storage.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogError Log()
#define LogInfo Log()
#define VAR(x) (x)
static std::atomic_bool write_started{false}, write_active{false}, allow_write_to_finish{false}, clone_during_write{false};
namespace cv {
struct Mat {
    int cols = 2, rows = 2;
    bool empty() const { return false; }
    Mat clone() const {
        clone_during_write.store(write_active.load() && !allow_write_to_finish.load());
        return *this;
    }
};
struct Size { int width, height; };
void resize(const Mat&, Mat&, Size, double, double, int) {
    write_active.store(true); write_started.store(true);
    auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!allow_write_to_finish.load() && std::chrono::steady_clock::now() < until) std::this_thread::yield();
    write_active.store(false);
}
}
struct ControllerAgent {
    mutable std::mutex image_mutex_;
    cv::Mat image_;
    int image_raw_width_ = 2, image_raw_height_ = 2, image_target_width_ = 2, image_target_height_ = 2;
    int image_resize_method_ = 0;
    bool calc_target_image_size() { return true; }
    cv::Mat cached_image() const;
    bool postproc_screenshot(const cv::Mat& raw);
};
#include "controller_image_extracted.inc"

int main() {
    ControllerAgent agent;
    cv::Mat raw;
    bool write_result = false;
    std::thread writer([&] { write_result = agent.postproc_screenshot(raw); });
    auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!write_started.load() && std::chrono::steady_clock::now() < until) std::this_thread::yield();
    if (!write_started.load()) { allow_write_to_finish.store(true); writer.join(); return 1; }
    (void)agent.cached_image();
    allow_write_to_finish.store(true);
    writer.join();
    if (!write_result || !clone_during_write.load()) return 2;
    std::puts("cached_image cloned while postproc_screenshot was inside resize despite reader mutex");
    return 0;
}
