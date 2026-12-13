// Original ControllerAgent methods with a simulated control unit and scaling initialization.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <thread>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogError Log()
#define LogWarn Log()
#define LogInfo Log()
#define LogDebug Log()
#define VAR(x) (x)
namespace cv { struct Point { int x = 0, y = 0; }; }
using MaaOptionValue = void*;
using MaaOptionValueSize = uint64_t;
constexpr unsigned MaaControllerFeature_NoScalingTouchPoints = 1, MaaControllerFeature_UseMouseDownAndUpInsteadOfClick = 2;
struct ControlUnit {
    unsigned features = 0; int calls = 0, x = -1, y = -1;
    unsigned get_features() const { return features; }
    bool click(int px, int py) { ++calls; x = px; y = py; return true; }
    bool touch_down(int, int, int, int) { return true; }
};
struct ClickParam { cv::Point point; int contact = 0, pressure = 0; };
struct ControllerAgent {
    ControlUnit* control_unit_ = nullptr;
    int image_raw_width_ = 0, image_raw_height_ = 0, image_target_width_ = 0, image_target_height_ = 0;
    int image_target_expand_width_ = 0, image_target_expand_height_ = 0, image_target_long_side_ = 0, image_target_short_side_ = 720;
    bool image_use_raw_size_ = false;
    bool init_scale_info() { return false; }
    void remember_touch_down(int, bool) {}
    bool release_touch_if_held(int) { return true; }
    bool handle_click(const ClickParam&);
    cv::Point preproc_touch_point(const cv::Point&);
    bool calc_target_image_size();
    void clear_target_image_size();
    bool set_image_target_long_side(MaaOptionValue, MaaOptionValueSize);
    bool set_image_target_short_side(MaaOptionValue, MaaOptionValueSize);
};
#include "controller_touch_extracted.inc"

int main() {
    ControlUnit unit; ControllerAgent agent; agent.control_unit_ = &unit;
    agent.image_raw_width_ = 320; agent.image_raw_height_ = 240;
    if (!agent.calc_target_image_size() || agent.image_target_width_ != 960 || agent.image_target_height_ != 720) return 1;
    const auto edge = agent.preproc_touch_point({959, 719});
    if (edge.x != 320 || edge.y != 240) return 2;
    if (!agent.handle_click({{959, 719}}) || unit.calls != 1 || unit.x != 320 || unit.y != 240) return 3;
    std::puts("default scale 320x240 -> 960x720: last pixel maps to (320,240), passed to click");

    agent.image_raw_width_ = 1920; agent.image_raw_height_ = 1080;
    if (!agent.calc_target_image_size()) return 4;
    const auto downscaled_edge = agent.preproc_touch_point({1279, 719});
    if (downscaled_edge.x != 1919 || downscaled_edge.y != 1079) return 5;
    std::puts("default scale 1920x1080 -> 1280x720: last pixel maps to (1919,1079)");

    agent.image_target_width_ = 0; agent.image_target_height_ = 0;
    if (!agent.handle_click({{600, 400}}) || unit.calls != 2 || unit.x != 0 || unit.y != 0) return 6;
    std::puts("simulated scale initialization failure: click still invoked at (0,0)");

    unit.features = MaaControllerFeature_NoScalingTouchPoints;
    const auto unchanged = agent.preproc_touch_point({600,400});
    if (unchanged.x != 600 || unchanged.y != 400) return 7;
    std::puts("NoScalingTouchPoints feature: input point is passed through");

    agent.image_raw_width_ = 3840; agent.image_raw_height_ = 1080;
    int32_t long_side = 1;
    if (!agent.set_image_target_long_side(&long_side, sizeof(long_side)) || !agent.calc_target_image_size()) return 8;
    std::printf("3840x1080 with long side 1: accepted=%d target=%dx%d\n", 1, agent.image_target_width_, agent.image_target_height_);
    if (agent.image_target_width_ != 1 || agent.image_target_height_ != 0) return 9;
    int32_t short_side = -720;
    if (!agent.set_image_target_short_side(&short_side, sizeof(short_side)) || !agent.calc_target_image_size()) return 10;
    std::printf("3840x1080 with short side -720: accepted=%d target=%dx%d\n", 1, agent.image_target_width_, agent.image_target_height_);
    if (agent.image_target_width_ >= 0 || agent.image_target_height_ != -720) return 11;
    return 0;
}
