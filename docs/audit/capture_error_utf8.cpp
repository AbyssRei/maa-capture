// Actual public header's error builder with valid UTF-8 boundary inputs.
#include "maa-capture/CaptureTypes.hpp"
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

static bool probe(const char* name, const std::string& message, const std::string& domain,
                  bool expected_throw, size_t expected_length = 0) {
    try {
        auto error = mws::capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, message, 0, 0, domain);
        const auto length = std::strlen(error.message);
        const bool valid = mws::valid_text(error.message) && mws::valid_text(error.native_domain);
        std::printf("%s threw=0 code=%u message_bytes=%zu domain_bytes=%zu valid=%d\n",
            name, error.code, length, std::strlen(error.native_domain), valid);
        return !expected_throw && valid && length == expected_length;
    } catch (const std::invalid_argument&) {
        std::printf("%s threw=1 invalid_argument\n", name);
        return expected_throw;
    }
}
int main() {
    const std::string character = "\xe4\xb8\xad"; // U+4E2D, three UTF-8 bytes.
    return probe("ascii_256", std::string(256, 'a'), "", false, 255) &&
           probe("utf8_fits", std::string(252, 'a') + character, "", false, 255) &&
           probe("utf8_cut", std::string(254, 'a') + character, "", true) &&
           probe("domain_fits", "error", std::string(63, 'd'), false, 5) &&
           probe("domain_long", "error", std::string(64, 'd'), true) ? 0 : 1;
}
