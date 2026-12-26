#include "maa-capture/CaptureTypes.hpp"
#include <cstdio>
#include <cstring>
#include <string_view>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    using namespace std::literals;
    char out[5];
    const char zeros[sizeof(out)] {};
    for (auto text : {std::string_view{}, ""sv}) {
        std::memset(out, 'x', sizeof(out));
        mws::copy_text(out, text);
        CHECK(std::memcmp(out, zeros, sizeof(out)) == 0);
    }
    const auto error = mws::capture_error(MAA_WS_OK, 0, {});
    CHECK(error.message[0] == 0 && error.native_domain[0] == 0);
    mws::copy_text(out, "abcd");
    CHECK(std::memcmp(out, "abcd", sizeof(out)) == 0);
    mws::copy_text(out, "\xc3\xa9");
    CHECK(std::memcmp(out, "\xc3\xa9\0\0", sizeof(out)) == 0);
    for (auto invalid : {"abcde"sv, "a\0b"sv, "\xff"sv}) {
        try {
            mws::copy_text(out, invalid);
            return 1;
        } catch (const std::invalid_argument&) {
            CHECK(std::memcmp(out, "\xc3\xa9\0\0", sizeof(out)) == 0);
        }
    }
}
