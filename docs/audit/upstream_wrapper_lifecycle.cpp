// Actual fixed upstream wrapper/helper versus the local wrapper, with a hidden
// test-owned window and test-only private state access. No capture is requested.
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <thread>
#include "PrintWindowWithPseudoMinimizeScreencap.h"
#include "maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h"

namespace audit_access {
template<class Tag, typename Tag::type Value> struct Reveal {
    friend typename Tag::type member(Tag) { return Value; }
};
using UpperWrapper = upstream_audit::PrintWindowWithPseudoMinimizeScreencap;
using UpperHelper = upstream_audit::PseudoMinimizeHelper;
using LocalWrapper = mws::PrintWindowWithPseudoMinimizeScreencap;
using LocalHelper = mws::PseudoMinimizeHelper;
struct UpperHelperMember { using type = UpperHelper UpperWrapper::*; friend type member(UpperHelperMember); };
struct UpperRunning { using type = std::atomic<bool> UpperHelper::*; friend type member(UpperRunning); };
struct UpperThread { using type = std::thread UpperHelper::*; friend type member(UpperThread); };
struct LocalHelperMember { using type = LocalHelper LocalWrapper::*; friend type member(LocalHelperMember); };
struct LocalRunning { using type = bool LocalHelper::*; friend type member(LocalRunning); };
template struct Reveal<UpperHelperMember, &UpperWrapper::helper_>;
template struct Reveal<UpperRunning, &UpperHelper::running_>;
template struct Reveal<UpperThread, &UpperHelper::monitor_thread_>;
template struct Reveal<LocalHelperMember, &LocalWrapper::helper_>;
template struct Reveal<LocalRunning, &LocalHelper::running_>;
}

int main() {
    HWND window = CreateWindowExW(0, L"STATIC", L"audit", WS_OVERLAPPED,
                                  0, 0, 80, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!window) return 77;
    int result = 0;
    {
        upstream_audit::PrintWindowWithPseudoMinimizeScreencap upper(window);
        mws::PrintWindowWithPseudoMinimizeScreencap local(
            mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(window), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId()));
        auto& upper_helper = upper.*member(audit_access::UpperHelperMember{});
        auto& local_helper = local.*member(audit_access::LocalHelperMember{});
        const bool upper_started = (upper_helper.*member(audit_access::UpperRunning{})).load();
        const bool upper_thread = (upper_helper.*member(audit_access::UpperThread{})).joinable();
        const bool local_started = local_helper.*member(audit_access::LocalRunning{});
        upper.inactive(); local.inactive();
        const bool upper_still_started = (upper_helper.*member(audit_access::UpperRunning{})).load();
        const bool upper_still_joinable = (upper_helper.*member(audit_access::UpperThread{})).joinable();
        const bool local_still_started = local_helper.*member(audit_access::LocalRunning{});
        std::printf("after construction: upstream running=%d thread_joinable=%d local running=%d\n",
                    upper_started, upper_thread, local_started);
        std::printf("after inactive: upstream running=%d thread_joinable=%d local running=%d\n",
                    upper_still_started, upper_still_joinable, local_still_started);
        if (!upper_started || !upper_thread || local_started || !upper_still_started ||
            !upper_still_joinable || local_still_started) result = 1;
    }
    DestroyWindow(window);
    return result;
}
