// Real local Manager and fixed upstream GDI source, with the upstream image
// type replaced by the audit Mat shim. Only this process's window is changed.
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/PseudoMinimizeHelper.h"
#include "GdiScreencap.h"
#include <windows.h>
#include <cstdio>

static LRESULT CALLBACK window_proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint {};
        HDC dc = BeginPaint(h, &paint);
        RECT rect {0, 0, 100, 80};
        HBRUSH brush = CreateSolidBrush(RGB(255, 0, 0));
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        EndPaint(h, &paint);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
int main() {
    const auto old_dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls {}; cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"MwsAuditGdiPseudo"; cls.lpfnWndProc = window_proc;
    if (!RegisterClassW(&cls)) return 1;
    HWND h = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, cls.lpszClassName, L"GDI pseudo audit",
                             WS_POPUP, 60, 60, 100, 80, nullptr, nullptr, cls.hInstance, nullptr);
    if (!h) { UnregisterClassW(cls.lpszClassName, cls.hInstance); return 2; }
    ShowWindow(h, SW_SHOWNOACTIVATE); UpdateWindow(h);
    int rc = 0;
    {
        auto target = mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(h), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId());
        mws::ScreencapMgr manager({target, mws::Method_GDI});
        if (!manager.connect()) rc = 3;
        if (!rc) {
            auto baseline = manager.screencap();
            upstream_audit::GdiScreencap upstream(h);
            auto upper_baseline = upstream.screencap();
            if (!baseline || !upper_baseline || baseline->image.cols != 100 || baseline->image.rows != 80 ||
                upper_baseline->cols != 100 || upper_baseline->rows != 80) rc = 77;
            else {
                auto* local = baseline->image.data + 40 * baseline->image.step + 50 * 3;
                auto* upper = upper_baseline->data + 40 * upper_baseline->step + 50 * 3;
                std::printf("baseline local_bgr=%u,%u,%u upstream_bgr=%u,%u,%u\n",
                            local[0], local[1], local[2], upper[0], upper[1], upper[2]);
                if (local[0] != 0 || local[1] != 0 || local[2] != 255 ||
                    upper[0] != 0 || upper[1] != 0 || upper[2] != 255) rc = 77;
            }
        }
        if (!rc) {
            ShowWindow(h, SW_SHOWMINNOACTIVE);
            mws::PseudoMinimizeHelper helper(h);
            if (!IsIconic(h) || !helper.start() || !helper.ensure_not_minimized() || IsIconic(h) ||
                !mws::PseudoMinimizeHelper::logically_minimized(h)) rc = 77;
            if (!rc) {
                auto local = manager.screencap();
                auto local_error = manager.last_error();
                upstream_audit::GdiScreencap upstream(h);
                auto upper = upstream.screencap();
                std::printf("pseudo: iconic=%d logical=%d local_success=%d local_error=%u upstream_success=%d",
                            bool(IsIconic(h)), mws::PseudoMinimizeHelper::logically_minimized(h), bool(local), local_error.code, bool(upper));
                if (upper && upper->cols > 50 && upper->rows > 40) {
                    auto* p = upper->data + 40 * upper->step + 50 * 3;
                    std::printf(" upstream_center_bgr=%u,%u,%u", p[0], p[1], p[2]);
                }
                std::puts("");
                if (local || local_error.code != MAA_WS_UNSUPPORTED_GEOMETRY) rc = 4;
            }
            if (!helper.stop() && !rc) rc = 5;
        }
        manager.inactive();
    }
    DestroyWindow(h);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (old_dpi) SetThreadDpiAwarenessContext(old_dpi);
    return rc;
}
