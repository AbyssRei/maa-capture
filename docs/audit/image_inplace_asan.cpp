// Run in an isolated process; an ASan pass does not prove suballocation safety.
#include "maa-capture/Image.hpp"
#include <cstdio>
#include <cstring>

int main() {
    mws::Image input(1, 2, 4);
    std::memset(input.data, 0x5a, 8);
    std::puts("Attempting BGRA to BGR in place.");
    std::fflush(stdout);
    mws::cvt_bgra_to_bgr(input, input);
    std::puts("Conversion returned without ASan report; this does not prove safety.");
    return 0;
}
