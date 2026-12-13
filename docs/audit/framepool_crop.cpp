#include <cassert>
#include <iostream>
#include <optional>

struct Raw { int cols; int rows; };
struct ROI { int x; int y; int width; int height; bool operator==(const ROI&) const = default; };
constexpr int MAA_WS_UNSUPPORTED_GEOMETRY = 1;
constexpr int MAA_WS_STAGE_CAPTURE = 2;
int error_ = 0;
int method_ = 0;
int capture_error(int code, int, const char*, int) { return code; }

#include "framepool_crop_extracted.inc"

int main()
{
    const Raw raw{100, 80};
    auto check = [&](ROI input, ROI expected, bool local_accepts) {
        auto u = upstream(raw, input.x, input.y, input.width, input.height);
        error_ = 0;
        auto l = local(raw, input.x, input.y, input.width, input.height);
        if (!u || !(*u == expected) || bool(l) != local_accepts ||
            (local_accepts && !(*l == expected)) || (!local_accepts && error_ != MAA_WS_UNSUPPORTED_GEOMETRY)) {
            std::cerr << "Unexpected crop result\n";
            return false;
        }
        return true;
    };
    bool ok = check({5, 5, 40, 30}, {5, 5, 40, 30}, true)
        && check({-5, -7, 40, 30}, {0, 0, 40, 30}, false)
        && check({5, 5, 120, 90}, {0, 0, 100, 80}, false)
        && check({80, 70, 30, 20}, {70, 60, 30, 20}, false);
    std::cout << (ok ? "4 crop cases passed\n" : "Crop cases failed\n");
    return ok ? 0 : 1;
}
