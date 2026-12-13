// Probe the actual header-only dispatcher; value 5 is in the enum's representable
// range but is not one of its declared conversion codes.
#include "maa-capture/Image.hpp"
#include <cstdio>

int main()
{
    mws::Image src(1, 1, 3), unknown, no_conversion, converted;
    src.data[0] = 1;
    src.data[1] = 2;
    src.data[2] = 3;
    mws::cvt_color(src, unknown, static_cast<mws::ColorConversionCode>(5));
    mws::cvt_color(src, no_conversion, mws::COLOR_NONE);
    mws::cvt_color(src, converted, mws::COLOR_RGB2BGR);
    const bool ok = unknown.data == src.data && no_conversion.data == src.data
        && converted.data != src.data && converted.data[0] == 3 && converted.data[2] == 1;
    std::printf("unknown_alias=%d none_alias=%d rgb=%u,%u,%u: %s\n",
        unknown.data == src.data, no_conversion.data == src.data,
        converted.data[0], converted.data[1], converted.data[2], ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
