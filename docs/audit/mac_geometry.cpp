// Source expressions extracted from the fixed macOS implementation. No macOS API.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
struct Rect { struct { double width, height; } size; };
struct Info { double scale_x, scale_y; std::uint32_t pixel_width, pixel_height; };
#include "mac_geometry_extracted.inc"

bool check(const char* name, double width, double scale, bool rejected) {
    const bool actual = rejects_geometry({{width, 10}}, scale);
    std::printf("%s guard_rejected=%d\n", name, actual);
    return actual == rejected;
}
int main() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    if (!check("normal", 100, 1, false) || !check("fractional", 100.5, 1, true) ||
        !check("nan_width", nan, 1, false) || !check("infinite_width", inf, 1, false) ||
        !check("large_width", 1e20, 1, false) || !check("nan_scale", 100, nan, true) ||
        !check("negative_width", -1, 1, false)) return 1;
    Info info {1, 1, 1, 1};
    assign_pixels({{4294967296.0, 10}}, info);
    std::printf("width=4294967296 assigned_uint32=%u height=%u\n", info.pixel_width, info.pixel_height);
    return info.pixel_width == 0 && info.pixel_height == 10 ? 0 : 2;
}
