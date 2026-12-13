// Executes the exact extracted entry methods with controlled frame results.
#include "maa-capture/Image.hpp"
#include "MaaUtils/Logger.h"
#include <cstdio>
#include <optional>
#include <vector>

struct Packet { unsigned char pixel, alpha; };
struct Operation { bool check(int&, int) { return true; } };
namespace cv {
struct Vec4b {
    unsigned char value[4] {};
    unsigned char operator[](int i) const { return value[i]; }
};
struct Mat {
    Vec4b pixel;
    template<class T> const T* end() const { return reinterpret_cast<const T*>(&pixel) + 1; }
};
}
struct Base {
    std::vector<Packet> frames;
    size_t calls = 0;
    bool output_just_initialized_ = true;
    bool d3d_device_ = true, dxgi_factory_ = true;
    Operation* operation_ = nullptr;
    int error_ = 0, method_ = 0;
    bool init() { return true; }
    bool ensure_output_for_monitor() { return true; }
    void uninit() {}
    std::optional<Packet> take() {
        const auto index = calls++;
        if (index >= frames.size()) return {};
        return frames[index];
    }
};
namespace upstream_probe {
cv::Mat bgra_to_bgr(const cv::Mat& image) { return image; }
struct DesktopDupScreencap : Base {
    std::optional<cv::Mat> screencap_impl() {
        auto p = take(); if (!p) return {};
        cv::Mat result; result.pixel.value[0] = p->pixel; result.pixel.value[3] = p->alpha; return result;
    }
    std::optional<cv::Mat> screencap();
};
}
namespace local_probe {
using mws::Image;
using mws::Pixel4;
using mws::bgra_to_bgr;
struct DesktopDupScreencap : Base {
    std::optional<Image> screencap_impl() {
        auto p = take(); if (!p) return {};
        Image result(1, 1, 4); result.data[0] = p->pixel; result.data[3] = p->alpha; return result;
    }
    std::optional<Image> capture_image();
};
}
#include "dxgi_warmup_extracted.inc"

int main() {
    {
        upstream_probe::DesktopDupScreencap upper; local_probe::DesktopDupScreencap local;
        upper.frames = local.frames = {{17, 255}};
        auto u = upper.screencap(); auto l = local.capture_image();
        if (u || !l || l->data[0] != 17 || upper.calls != 2 || local.calls != 1) return 1;
        std::puts("only first frame: upper fails after second acquisition; local returns first");
    }
    {
        upstream_probe::DesktopDupScreencap upper; local_probe::DesktopDupScreencap local;
        upper.frames = local.frames = {{17, 255}, {34, 255}};
        auto u = upper.screencap(); auto l = local.capture_image();
        if (!u || !l || u->pixel.value[0] != 34 || l->data[0] != 17) return 2;
        std::puts("two valid frames: upper returns second; local returns first");
    }
    {
        upstream_probe::DesktopDupScreencap upper; local_probe::DesktopDupScreencap local;
        upper.frames = local.frames = {{1, 0}, {2, 0}, {3, 0}, {4, 0}};
        auto u = upper.screencap(); auto l = local.capture_image();
        if (!u || !l || u->pixel.value[0] != 4 || l->data[0] != 4 ||
            !upper.output_just_initialized_ || !local.output_just_initialized_) return 3;
        std::puts("four invalid alpha frames: both return unchecked fourth and retain warmup state");
    }
    {
        upstream_probe::DesktopDupScreencap upper; local_probe::DesktopDupScreencap local;
        upper.frames = local.frames = {{1, 0}, {2, 0}, {3, 0}, {4, 255}, {5, 255}};
        auto first_u = upper.screencap(); auto first_l = local.capture_image();
        if (!first_u || !first_l || !upper.output_just_initialized_ || !local.output_just_initialized_) return 4;
        auto second_u = upper.screencap(); auto second_l = local.capture_image();
        if (second_u || !second_l || second_l->data[0] != 5 || upper.calls != 6 || local.calls != 5) return 5;
        std::puts("fourth valid after three invalid: both repeat warmup; upper loses next sole valid frame");
    }
    return 0;
}
