// The two displayed windows are owned by this test. Only their known colors are reported.
#define NOMINMAX
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

LRESULT CALLBACK fixture_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT ps {}; HDC dc = BeginPaint(window, &ps);
        RECT r {}; GetClientRect(window, &r);
        const auto color = GetWindowLongPtrW(window, GWLP_USERDATA);
        HBRUSH brush = CreateSolidBrush(color == 1 ? RGB(255, 0, 0) : RGB(0, 255, 0));
        FillRect(dc, &r, brush); DeleteObject(brush); EndPaint(window, &ps); return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
int main(int argc, char** argv) {
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--serve" && std::string_view(argv[1]) != "--cache")) return 64;
    const bool serve = argc == 2 && std::string_view(argv[1]) == "--serve";
    const bool cache = argc == 2 && std::string_view(argv[1]) == "--cache";
    auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls {}; cls.hInstance = GetModuleHandleW(nullptr); cls.lpfnWndProc = fixture_proc;
    cls.lpszClassName = L"MwsRoiGapAudit";
    if (!RegisterClassW(&cls)) return 2;
    MONITORINFO info {}; info.cbSize = sizeof(info);
    POINT origin {0, 0};
    if (!GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info)) return 3;
    const int x = info.rcWork.left + 40, y = info.rcWork.top + 40;
    auto create = [&](int left, int top, int width, int height, LONG_PTR color) {
        HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"ROI audit",
            WS_POPUP, left, top, width, height, nullptr, nullptr, cls.hInstance, nullptr);
        if (h) { SetWindowLongPtrW(h, GWLP_USERDATA, color); ShowWindow(h, SW_SHOWNOACTIVATE); UpdateWindow(h); }
        return h;
    };
    HWND background = create(x, y, 300, 120, 0);
    HWND target = create(x + 50, y + 20, 100, 80, 1);
    if (!background || !target) { if (target) DestroyWindow(target); if (background) DestroyWindow(background); return 4; }
    int result = 0;
    {
        std::jthread pulse([&](std::stop_token stop) {
            unsigned n = 0;
            while (!stop.stop_requested()) {
                // Animate the adjacent owned window, not the target. Desktop duplication
                // sees a new sample while all target pixels remain deterministic.
                if (HDC dc = GetDC(background)) {
                    const auto color = RGB((++n) % 255, 255, 0);
                    const RECT patch {0, 0, 24, 16};
                    if (const auto brush = CreateSolidBrush(color)) {
                        FillRect(dc, &patch, brush);
                        DeleteObject(brush);
                    }
                    ReleaseDC(background, dc);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        });
        if (serve) {
            std::printf("fixture_hwnd=%llu fixture_pid=%lu\n", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(target)), GetCurrentProcessId());
            std::fflush(stdout);
            std::atomic_bool finished = false;
            std::jthread input([&] { std::getchar(); finished.store(true); });
            while (!finished.load()) {
                MSG message {};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&message); DispatchMessageW(&message);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        } else {
        mws::ScreencapMgr manager({mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(target), MAA_WS_PLATFORM_WINDOWS,
            GetCurrentProcessId()), mws::Method_DXGI_DesktopDup_Window, cache ? MAA_WS_POLICY_DXGI_CACHE : 0});
        const bool connected = manager.connect();
        auto first = connected ? manager.screencap() : std::optional<mws::CaptureFrame>{};
        auto next = first ? manager.screencap() : std::optional<mws::CaptureFrame>{};
        if (!next) {
            std::printf("capture failed connected=%d code=%u\n", connected, manager.last_error().code); result = 5;
        } else {
            MaaWSImageView view {}; view.struct_size = sizeof(view);
            if (!MaaWSFrameGetImage(&*next, &view)) result = 6;
            else {
                const auto* inside = view.data + 10 * view.step + 20 * 3;
                const auto* gap = view.data + 10 * view.step + view.width * 3;
                std::printf("cache=%d first_step=%llu size=%ux%u step=%llu data_size=%llu inside_BGR=%u,%u,%u gap_BGR=%u,%u,%u\n",
                    cache, static_cast<unsigned long long>(first->image.step), view.width, view.height, static_cast<unsigned long long>(view.step),
                    static_cast<unsigned long long>(view.data_size), inside[0], inside[1], inside[2], gap[0], gap[1], gap[2]);
                if (first->image.step != 300 || view.width != 100 || view.height != 80 || view.step <= view.width * 3 ||
                    inside[0] != 0 || inside[1] != 0 || inside[2] != 255 ||
                    gap[0] != 0 || gap[1] != 255 || gap[2] != 0) result = 7;
            }
        }
        manager.inactive();
        }
        pulse.request_stop();
    }
    DestroyWindow(target); DestroyWindow(background); UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (dpi) SetThreadDpiAwarenessContext(dpi);
    return result;
}
