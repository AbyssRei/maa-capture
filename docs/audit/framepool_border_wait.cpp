#include "MaaUtils/Logger.h"
#include <chrono>
#include <cstdio>
#include <string>

// All OS, WinRT, cancellation and session operations are deterministic fakes.
static bool supported = true, interrupt_during_wait = false, interrupted = false;
static bool finish = false, allowed = false;
static int wait_seconds = 0, starts = 0, toggles = 0, cursors = 0, secondary = 0;
namespace winrt {
struct hresult_error { int code() const { return -1; } std::string message() const { return {}; } };
inline std::string to_string(const std::string& s) { return s; }
namespace Windows::Foundation {
enum class AsyncStatus { Completed, Started };
namespace Metadata {
struct ApiInformation {
    static bool IsApiContractPresent(const wchar_t*, int) { return supported; }
    static bool IsTypePresent(const wchar_t*) { return supported; }
    static bool IsPropertyPresent(const wchar_t*, const wchar_t*) { return supported; }
};
}}
namespace Windows::Security::Authorization::AppCapabilityAccess {
enum class AppCapabilityAccessStatus { Allowed, Denied };
}
namespace Windows::Graphics::Capture {
enum class GraphicsCaptureAccessKind { Borderless };
struct FakeAsync {
    Windows::Foundation::AsyncStatus wait_for(std::chrono::seconds seconds) {
        wait_seconds = static_cast<int>(seconds.count());
        if (interrupt_during_wait) interrupted = true;
        return finish ? Windows::Foundation::AsyncStatus::Completed : Windows::Foundation::AsyncStatus::Started;
    }
    Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus GetResults() {
        using Status = Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus;
        return allowed ? Status::Allowed : Status::Denied;
    }
};
struct GraphicsCaptureAccess { static FakeAsync RequestAccessAsync(GraphicsCaptureAccessKind) { return {}; } };
}}
struct Session {
    void IsBorderRequired(bool) { ++toggles; }
    void StartCapture() { ++starts; }
};
struct Error {};
static Error framepool_error(const char*, int) { return {}; }
#define DECLARE_PROBE(ns) namespace ns { struct FramePoolProbe { \
    Session cap_session_; Error error_; void try_disable_border(); bool init_tail(); \
    void try_disable_cursor() { ++cursors; } void try_include_secondary_windows() { ++secondary; } \
}; }
DECLARE_PROBE(upstream_probe)
DECLARE_PROBE(local_probe)
#include "framepool_border_extracted.inc"

template<class Probe> bool run() {
    Probe probe;
    supported = true; finish = false; allowed = false; interrupt_during_wait = true;
    interrupted = false; wait_seconds = starts = toggles = cursors = secondary = 0;
    if (!probe.init_tail() || !interrupted || wait_seconds != 5 || starts != 1 || toggles != 0 || cursors != 1 || secondary != 1) return false;
    finish = allowed = true; interrupted = false; starts = toggles = 0;
    if (!probe.init_tail() || !interrupted || starts != 1 || toggles != 1) return false;
    supported = false; interrupted = false; wait_seconds = starts = toggles = 0;
    if (!probe.init_tail() || interrupted || wait_seconds != 0 || starts != 1 || toggles != 0) return false;
    return true;
}
int main() {
    if (!run<upstream_probe::FramePoolProbe>() || !run<local_probe::FramePoolProbe>()) return 1;
    std::puts("Both extracted paths request a 5-second wait and continue to StartCapture after a simulated interruption; unsupported feature skips wait.");
}
