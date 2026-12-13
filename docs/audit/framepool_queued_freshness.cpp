// Test-only synchronized FramePool experiment on an owned visible window.
// MSVC private-member access is used only to observe/control the fixture.
#define NOMINMAX
#include "maa-capture/Windows/FramePoolScreencap.h"
#include "maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>

namespace access {
template <class Tag, typename Tag::type Ptr> struct Reveal { friend typename Tag::type member(Tag) { return Ptr; } };
using Local = mws::FramePoolScreencap;
struct Ready { using type = std::shared_ptr<std::atomic_bool> Local::*; friend type member(Ready); };
struct NativeTime { using type = int64_t Local::*; friend type member(NativeTime); };
struct Selected { using type = std::shared_ptr<mws::ScreencapBase> mws::ScreencapMgr::*; friend type member(Selected); };
struct Inner { using type = Local mws::FramePoolWithPseudoMinimizeScreencap::*; friend type member(Inner); };
struct Mutex { using type = std::recursive_mutex mws::ScreencapBase::*; friend type member(Mutex); };
template struct Reveal<Ready, &Local::frame_ready_>;
template struct Reveal<NativeTime, &Local::native_sample_time_>;
template struct Reveal<Selected, &mws::ScreencapMgr::selected_>;
template struct Reveal<Inner, &mws::FramePoolWithPseudoMinimizeScreencap::inner_>;
template struct Reveal<Mutex, &mws::ScreencapBase::capture_mutex_>;
}
struct ControlledFramePool : mws::FramePoolScreencap {
    explicit ControlledFramePool(mws::CaptureTarget target) : FramePoolScreencap(std::move(target), true) {}
    std::unique_lock<std::recursive_mutex> hold_publication() { return std::unique_lock(capture_mutex_); }
};
static int color = 0;
static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT ps {}; HDC dc = BeginPaint(hwnd, &ps); RECT rect {}; GetClientRect(hwnd, &rect);
        HBRUSH brush = CreateSolidBrush(color ? RGB(0, 255, 0) : RGB(255, 0, 0));
        FillRect(dc, &rect, brush); DeleteObject(brush); EndPaint(hwnd, &ps); return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
int main() {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls {}; cls.hInstance = instance; cls.lpfnWndProc = window_proc; cls.lpszClassName = L"MwsQueuedFreshnessAudit";
    if (!RegisterClassW(&cls)) return 1;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"queued frame audit",
        WS_POPUP, 70, 70, 100, 80, nullptr, nullptr, instance, nullptr);
    if (!window) return 2;
    ShowWindow(window, SW_SHOWNOACTIVATE); UpdateWindow(window);
    int result = 0;
    {
        ControlledFramePool backend(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(window), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId()));
        auto first = backend.screencap();
        if (!first) { std::printf("first frame failed: %u %s\n", backend.last_error().code, backend.last_error().message); result = 3; }
        else {
            auto lock = backend.hold_publication();
            const auto ready = backend.*member(access::Ready{});
            if (!ready) result = 4;
            else {
                ready->store(false);
                color = 1; InvalidateRect(window, nullptr, FALSE); UpdateWindow(window);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                while (!ready->load() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(10));
                if (!ready->load()) { std::puts("No FrameArrived event observed; inconclusive"); result = 77; }
                else {
                    // Background cache refresh cannot acquire the held publication lock.
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                    LARGE_INTEGER qpc {}, frequency {};
                    QueryPerformanceCounter(&qpc); QueryPerformanceFrequency(&frequency);
                    auto operation = std::make_shared<mws::CaptureOperation>();
                    operation->stage = MAA_WS_STAGE_CAPTURE;
                    operation->policy_flags = MAA_WS_POLICY_FRESH_ONLY;
                    backend.set_operation(operation);
                    auto captured = backend.screencap();
                    const auto native_time = backend.*member(access::NativeTime{});
                    backend.set_operation(nullptr);
                    const long double qpc_100ns = static_cast<long double>(qpc.QuadPart) * 10000000.0L / frequency.QuadPart;
                    const double before_ms = static_cast<double>((qpc_100ns - native_time) / 10000.0L);
                    std::printf("fresh_frame=%d flags=%u native_before_request_ms=%.3f sample_after_request=%d error=%u\n",
                        captured.has_value(), captured ? captured->sample.flags : 0, before_ms,
                        captured && captured->sample.sampled_at_ns >= operation->started_ns, backend.last_error().code);
                    if (!captured || !(captured->sample.flags & MAA_WS_SAMPLE_NEW) ||
                        captured->sample.sampled_at_ns < operation->started_ns || before_ms < 50) result = 5;
                }
            }
        }
        backend.inactive();
    }
    if (!result) {
        const auto target = mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(window), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId());
        mws::ScreencapMgr manager({target, mws::Method_FramePool, MAA_WS_POLICY_FRAMEPOOL_CACHE | MAA_WS_POLICY_FRESH_ONLY, 200000000});
        if (!manager.connect()) { std::printf("manager connect failed: %u %s\n", manager.last_error().code, manager.last_error().message); result = 6; }
        else {
            auto selected = std::dynamic_pointer_cast<mws::FramePoolWithPseudoMinimizeScreencap>(manager.*member(access::Selected{}));
            if (!selected) result = 7;
            else {
                auto& backend = selected.get()->*member(access::Inner{});
                std::unique_lock lock(backend.*member(access::Mutex{}));
                const auto ready = backend.*member(access::Ready{});
                if (!ready) result = 8;
                else {
                    ready->store(false);
                    color = 0; InvalidateRect(window, nullptr, FALSE); UpdateWindow(window);
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                    while (!ready->load() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    if (!ready->load()) { std::puts("Manager: no FrameArrived event observed; inconclusive"); result = 77; }
                    else {
                        std::this_thread::sleep_for(std::chrono::milliseconds(300));
                        LARGE_INTEGER qpc {}, frequency {};
                        QueryPerformanceCounter(&qpc); QueryPerformanceFrequency(&frequency);
                        const uint64_t before_call = mws::capture_clock_ns();
                        auto frame = manager.screencap();
                        const auto native_time = backend.*member(access::NativeTime{});
                        const long double qpc_100ns = static_cast<long double>(qpc.QuadPart) * 10000000.0L / frequency.QuadPart;
                        const double before_ms = static_cast<double>((qpc_100ns - native_time) / 10000.0L);
                        std::printf("manager_frame=%d flags=%u native_before_call_ms=%.3f sample_after_call=%d error=%u\n",
                            frame.has_value(), frame ? frame->sample.flags : 0, before_ms,
                            frame && frame->sample.sampled_at_ns >= before_call, manager.last_error().code);
                        if (!frame || !(frame->sample.flags & MAA_WS_SAMPLE_NEW) ||
                            frame->sample.sampled_at_ns < before_call || before_ms < 200) result = 9;
                    }
                }
            }
        }
        manager.inactive();
    }
    DestroyWindow(window); UnregisterClassW(cls.lpszClassName, instance);
    return result;
}
