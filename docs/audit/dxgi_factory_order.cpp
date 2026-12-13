// Exact entry/init/output-selection methods; DXGI objects and frames are simulated.
#include "maa-capture/Image.hpp"
#include "maa-capture/CaptureTypes.h"
#include "MaaUtils/Logger.h"
#include <cstdint>
#include <cstdio>
#include <optional>

using HMONITOR = void*;
constexpr int MONITOR_DEFAULTTONEAREST = 2;
static HMONITOR MonitorFromWindow(void*, int) { return reinterpret_cast<HMONITOR>(1); }
struct Rect { long left = 0, top = 0, right = 1, bottom = 1; };
struct DXGI_OUTPUT_DESC { HMONITOR Monitor = nullptr; bool AttachedToDesktop = true; int Rotation = 1; Rect DesktopCoordinates; };
constexpr int DXGI_MODE_ROTATION_IDENTITY = 1, DXGI_MODE_ROTATION_UNSPECIFIED = 0;
#define FAILED(hr) ((hr) < 0)
struct Obj { void Release() {} };
struct Output : Obj { int GetDesc(DXGI_OUTPUT_DESC* desc) { *desc = {}; desc->Monitor = reinterpret_cast<HMONITOR>(1); return 0; } };
static int capture_error(int code, int, const char*, int, int = 0, const char* = "") { return code; }
struct Operation { bool check(int&, int) { return true; } };
namespace cv {
struct Vec4b { unsigned char value[4] {1, 2, 3, 255}; unsigned char operator[](int i) const { return value[i]; } };
struct Mat { Vec4b pixel; template<class T> const T* end() const { return reinterpret_cast<const T*>(&pixel) + 1; } };
}
struct Source {
    uint64_t native_id = 1, layout_before = 1;
    struct { uint64_t native_id = 1; } monitor;
    struct { double x = 0, y = 0, width = 1, height = 1; } desktop_rect;
    uint32_t pixel_width = 1, pixel_height = 1;
};
struct Base {
    Obj obj; Output output;
    Obj *d3d_device_ = nullptr, *dxgi_factory_ = nullptr, *dxgi_dup_ = nullptr, *readable_texture_ = nullptr, *dxgi_adapter_ = nullptr;
    Output* dxgi_output_ = nullptr;
    void* hwnd_ = reinterpret_cast<void*>(1); HMONITOR current_monitor_ = nullptr;
    struct { int type = MAA_WS_TARGET_MONITOR; } target_;
    Source source_; uint64_t output_layout_ = 0;
    bool output_just_initialized_ = false;
    Operation* operation_ = nullptr; int error_ = 0, method_ = 0;
    int factories = 0, devices = 0, resets = 0, fail_factory_call = 0;
    int find_calls = 0, primary_calls = 0, duplication_calls = 0;
    bool find_enabled = true;
    bool init_dxgi_factory() { ++factories; if (factories == fail_factory_call) return false; dxgi_factory_ = &obj; return true; }
    bool init_d3d_device() { ++devices; d3d_device_ = &obj; return true; }
    bool find_output_by_monitor(HMONITOR) { ++find_calls; if (!find_enabled) return false; dxgi_adapter_ = &obj; dxgi_output_ = &output; return true; }
    bool init_primary_output() { ++primary_calls; dxgi_adapter_ = &obj; dxgi_output_ = &output; return true; }
    bool init_output_duplication() { ++duplication_calls; dxgi_dup_ = &obj; return true; }
    void uninit() { ++resets; d3d_device_ = dxgi_factory_ = dxgi_dup_ = readable_texture_ = dxgi_adapter_ = nullptr;
        dxgi_output_ = nullptr; current_monitor_ = nullptr; output_layout_ = 0; output_just_initialized_ = false; }
};
namespace upstream_probe {
cv::Mat bgra_to_bgr(const cv::Mat& image) { return image; }
struct DesktopDupScreencap : Base {
    bool init(); bool ensure_output_for_monitor();
    std::optional<cv::Mat> screencap_impl() { return cv::Mat{}; }
    std::optional<cv::Mat> screencap();
};
}
namespace local_probe {
using mws::Image; using mws::Pixel4; using mws::bgra_to_bgr;
struct DesktopDupScreencap : Base {
    bool init(); bool ensure_output_for_monitor();
    std::optional<Image> screencap_impl() { Image i(1, 1, 4); i.data[3] = 255; return i; }
    std::optional<Image> capture_image();
};
}
#include "dxgi_warmup_extracted.inc"
#include "dxgi_init_extracted.inc"

int main() {
    upstream_probe::DesktopDupScreencap upper; local_probe::DesktopDupScreencap local;
    if (!upper.screencap() || !local.capture_image() || upper.factories != 1 || local.factories != 2) return 1;
    std::printf("normal upper factories=%d devices=%d; local factories=%d devices=%d resets=%d\n",
                upper.factories, upper.devices, local.factories, local.devices, local.resets);
    upstream_probe::DesktopDupScreencap upper_fail; local_probe::DesktopDupScreencap local_fail;
    upper_fail.fail_factory_call = local_fail.fail_factory_call = 2;
    bool upper_ok = upper_fail.screencap().has_value();
    bool local_ok = local_fail.capture_image().has_value();
    std::printf("second factory injected failure: upper=%d factories=%d; local=%d factories=%d error=%d\n",
                upper_ok, upper_fail.factories, local_ok, local_fail.factories, local_fail.error_);
    if (!upper_ok || local_ok || upper_fail.factories != 1 || local_fail.factories != 2 || local_fail.error_ != MAA_WS_TARGET_NOT_FOUND) return 2;
    bool retry = local_fail.capture_image().has_value();
    std::printf("local retry=%d factories=%d\n", retry, local_fail.factories);
    if (!retry || local_fail.factories != 4) return 3;
    upstream_probe::DesktopDupScreencap fallback; fallback.find_enabled = false;
    const bool fallback1 = fallback.screencap().has_value();
    const bool fallback2 = fallback.screencap().has_value();
    local_probe::DesktopDupScreencap strict; strict.find_enabled = false;
    const bool strict_ok = strict.capture_image().has_value();
    std::printf("unmatched monitor: upper results=%d,%d find=%d fallback=%d duplications=%d; local=%d fallback=%d error=%d\n",
                fallback1, fallback2, fallback.find_calls, fallback.primary_calls, fallback.duplication_calls,
                strict_ok, strict.primary_calls, strict.error_);
    if (!fallback1 || !fallback2 || fallback.find_calls != 2 || fallback.primary_calls != 2 ||
        fallback.duplication_calls != 2 || strict_ok || strict.primary_calls || strict.error_ != MAA_WS_TARGET_NOT_FOUND) return 4;
    upstream_probe::DesktopDupScreencap no_window; no_window.hwnd_ = nullptr;
    const bool no_window1 = no_window.screencap().has_value();
    const bool no_window2 = no_window.screencap().has_value();
    std::printf("null window: upper results=%d,%d find=%d fallback=%d duplications=%d\n",
                no_window1, no_window2, no_window.find_calls, no_window.primary_calls, no_window.duplication_calls);
    if (!no_window1 || !no_window2 || no_window.find_calls != 0 || no_window.primary_calls != 1 || no_window.duplication_calls != 1) return 5;

    upstream_probe::DesktopDupScreencap stable_upper;
    local_probe::DesktopDupScreencap stable_local;
    if (!stable_upper.screencap() || !stable_local.capture_image()) return 6;
    if (!stable_upper.screencap() || !stable_local.capture_image()) return 7;
    if (stable_upper.duplication_calls != 1 || stable_local.duplication_calls != 1) return 8;
    // Model only the token changing; both selected monitor and geometry stay fixed.
    stable_upper.source_.layout_before = stable_local.source_.layout_before = 2;
    if (!stable_upper.screencap() || !stable_local.capture_image()) return 9;
    std::printf("same monitor, changed layout token: upper duplications=%d local duplications=%d local resets=%d\n",
                stable_upper.duplication_calls, stable_local.duplication_calls, stable_local.resets);
    return stable_upper.duplication_calls == 1 && stable_local.duplication_calls == 2 && stable_local.resets == 2 ? 0 : 10;
}
