// The local Windows DLL and owned window are real; Closed is injected as a flag.
// Private-member access is an MSVC test seam, not a supported API.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

namespace access {
template<class Tag, typename Tag::type Ptr> struct Reveal { friend typename Tag::type member(Tag) { return Ptr; } };
using Backend = mws::FramePoolScreencap;
using Wrapper = mws::FramePoolWithPseudoMinimizeScreencap;
struct Selected { using type = std::shared_ptr<mws::ScreencapBase> mws::ScreencapMgr::*; friend type member(Selected); };
struct Inner { using type = Backend Wrapper::*; friend type member(Inner); };
struct Closed { using type = std::shared_ptr<std::atomic_bool> Backend::*; friend type member(Closed); };
template struct Reveal<Selected, &mws::ScreencapMgr::selected_>;
template struct Reveal<Inner, &Wrapper::inner_>;
template struct Reveal<Closed, &Backend::source_closed_>;
}
static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT ps {}; HDC dc = BeginPaint(hwnd, &ps); RECT r {}; GetClientRect(hwnd, &r);
        HBRUSH brush = CreateSolidBrush(RGB(255, 0, 0)); FillRect(dc, &r, brush); DeleteObject(brush);
        EndPaint(hwnd, &ps); return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
int main() {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls {}; cls.hInstance = instance; cls.lpfnWndProc = window_proc; cls.lpszClassName = L"MwsClosedDeliveryAudit";
    if (!RegisterClassW(&cls)) return 1;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"closed flag audit",
        WS_POPUP, 80, 80, 100, 80, nullptr, nullptr, instance, nullptr);
    if (!window) return 2;
    ShowWindow(window, SW_SHOWNOACTIVATE); UpdateWindow(window);
    int result = 0;
    {
        std::jthread pulse([&](std::stop_token stop) {
            unsigned count = 0;
            while (!stop.stop_requested()) {
                HDC dc = GetDC(window);
                if (dc) { SetPixel(dc, 0, 0, RGB(++count % 255, 0, 0)); ReleaseDC(window, dc); }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        const auto target = mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(window), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId());
        mws::ScreencapMgr manager({target, mws::Method_FramePool});
        if (!manager.connect()) { std::printf("connect failed: %u %s\n", manager.last_error().code, manager.last_error().message); result = 3; }
        else {
            auto first = manager.screencap();
            auto wrapper = std::dynamic_pointer_cast<access::Wrapper>(manager.*member(access::Selected{}));
            if (!first || !wrapper) result = 4;
            else {
                auto& backend = wrapper.get()->*member(access::Inner{});
                const auto closed = backend.*member(access::Closed{});
                if (!closed || closed->load()) result = 5;
                else {
                    closed->store(true); // Simulate the callback's effect without closing the actual window.
                    auto next = manager.screencap();
                    const bool flag_still_set = closed->load();
                    const bool pending_valid = next && wrapper->validate_pending_frame(*next);
                    const auto validation_error = wrapper->last_error();
                    std::printf("first=%d injected_closed=%d ordinary_frame=%d flag_after=%d same_frame_pending_valid=%d validation_error=%u connected=%d\n",
                        first.has_value(), 1, next.has_value(), flag_still_set, pending_valid, validation_error.code, manager.connected());
                    if (!next || !flag_still_set || pending_valid || validation_error.code != MAA_WS_TARGET_CHANGED || !manager.connected()) result = 6;
                }
            }
        }
        manager.inactive();
        pulse.request_stop();
    }
    DestroyWindow(window); UnregisterClassW(cls.lpszClassName, instance);
    return result;
}
