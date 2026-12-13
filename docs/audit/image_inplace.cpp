// Runs the actual header-only RGB conversion with distinct and aliased objects.
#include "maa-capture/Image.hpp"
#include <cstdio>
#include <cstring>

int main() {
    constexpr unsigned char source[6] {1, 2, 3, 4, 5, 6};
    constexpr unsigned char expected[6] {3, 2, 1, 6, 5, 4};
    mws::Image separate_input(1, 2, 3), separate_output;
    std::memcpy(separate_input.data, source, sizeof(source));
    mws::cvt_rgb_to_bgr(separate_input, separate_output);
    mws::Image inplace(1, 2, 3);
    std::memcpy(inplace.data, source, sizeof(source));
    mws::cvt_rgb_to_bgr(inplace, inplace);
    std::printf("separate=%u,%u,%u,%u,%u,%u inplace=%u,%u,%u,%u,%u,%u\n",
        separate_output.data[0], separate_output.data[1], separate_output.data[2],
        separate_output.data[3], separate_output.data[4], separate_output.data[5],
        inplace.data[0], inplace.data[1], inplace.data[2], inplace.data[3], inplace.data[4], inplace.data[5]);
    const bool ok = std::memcmp(separate_output.data, expected, 6) == 0 && std::memcmp(inplace.data, expected, 6) != 0;
    std::puts(ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
