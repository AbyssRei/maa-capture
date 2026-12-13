// Original macOS identity branch plus actual common same_source; system identities are simulated.
#include "CaptureInternal.hpp"
#include <cstdio>

#if defined(_WIN32) || defined(__APPLE__)
namespace mws::detail {
std::optional<std::vector<MaaWSMonitorInfo>> platform_monitors(MaaWSError&) { return {}; }
}
#endif

using mws::capture_error;
struct Target { uint64_t process_id = 0; };
struct Process { uint64_t pbi_start_tvsec, pbi_start_tvusec; };
#include "mac_identity_extracted.inc"

int main() {
    Target unspecified;
    Process original{100, 123};
    uint64_t remembered = 0;
    MaaWSError error{};
    if (!check_identity(unspecified, 10, original, remembered, error)) return 1;
    if (!check_identity(unspecified, 20, original, remembered, error)) return 2;
    Target fixed{10};
    if (check_identity(fixed, 20, original, remembered, error) || error.code != MAA_WS_TARGET_CHANGED) return 3;
    Process later{100, 124};
    if (check_identity(unspecified, 20, later, remembered, error) || error.code != MAA_WS_TARGET_CHANGED) return 4;

    MaaWSFrameInfo first{}, replacement{};
    first.native_id = replacement.native_id = 7;
    first.process_id = 10; replacement.process_id = 20;
    mws::copy_text(first.source_key, "macos:window:7:10:100000123");
    mws::copy_text(replacement.source_key, "macos:window:7:20:100000123");
    error = {};
    if (mws::detail::same_source(first, replacement, error) || error.code != MAA_WS_TARGET_CHANGED) return 5;
    error = {};
    if (!mws::detail::same_source(replacement, replacement, error)) return 6;
    std::puts("same birth, changed PID: identity branch accepts without fixed PID; same_source detects different records");
    std::puts("fixed PID or different birth: identity branch rejects; stable replacement record compares equal to itself");
    return 0;
}
