// Two sibling owned popups: the selected target is A, but GetLastActivePopup
// for their common root returns B. Windows and pixels belong to this process.
#include "maa-capture/ScreencapMgr.h"
#include "PrintWindowScreencap.h"
#include <windows.h>
#include <cstdio>

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* params = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(params->lpCreateParams));
    }
    if (msg == WM_PAINT || msg == WM_PRINT || msg == WM_PRINTCLIENT) {
        PAINTSTRUCT ps {};
        HDC dc = msg == WM_PAINT ? BeginPaint(hwnd, &ps) : reinterpret_cast<HDC>(wp);
        RECT r {}; GetClientRect(hwnd, &r);
        const auto color = static_cast<COLORREF>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        HBRUSH brush = CreateSolidBrush(color); FillRect(dc, &r, brush); DeleteObject(brush);
        if (msg == WM_PAINT) EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
static bool color(const uint8_t* p, unsigned b, unsigned g, unsigned r) {
    return p[0] == b && p[1] == g && p[2] == r;
}
int main() {
    const auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls {}; cls.hInstance = GetModuleHandleW(nullptr); cls.lpfnWndProc = proc; cls.lpszClassName = L"MwsAuditSiblings";
    if (!RegisterClassW(&cls)) return 1;
    HWND root = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"root", WS_POPUP,
                                60, 60, 100, 80, nullptr, nullptr, cls.hInstance, reinterpret_cast<void*>(RGB(0,0,255)));
    HWND a = root ? CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"target A", WS_POPUP,
                                    90, 80, 40, 30, root, nullptr, cls.hInstance, reinterpret_cast<void*>(RGB(255,0,0))) : nullptr;
    HWND b = root ? CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"sibling B", WS_POPUP,
                                    90, 80, 40, 30, root, nullptr, cls.hInstance, reinterpret_cast<void*>(RGB(0,255,0))) : nullptr;
    int rc = 0;
    if (!root || !a || !b) rc = 2;
    if (!rc) {
        ShowWindow(root, SW_SHOWNOACTIVATE); UpdateWindow(root);
        ShowWindow(a, SW_SHOWNOACTIVATE); UpdateWindow(a);
        ShowWindow(b, SW_SHOW); SetForegroundWindow(b); SetActiveWindow(b); UpdateWindow(b);
        const bool selected = GetAncestor(a, GA_ROOTOWNER) == root && GetAncestor(b, GA_ROOTOWNER) == root &&
            GetWindow(a, GW_OWNER) == root && GetWindow(b, GW_OWNER) == root &&
            GetLastActivePopup(root) == b && IsWindowVisible(a) && IsWindowVisible(b);
        if (!selected) rc = 77;
        if (!rc) {
            auto target = mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(a), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId());
            mws::ScreencapMgr manager({target, mws::Method_PrintWindow});
            if (!manager.connect()) rc = 3;
            auto local = rc ? std::optional<mws::CaptureFrame>{} : manager.screencap();
            upstream_audit::PrintWindowScreencap upstream(a);
            auto upper = upstream.screencap();
            const bool still_selected = GetLastActivePopup(root) == b && IsWindowVisible(b);
            if (!local || !upper || !still_selected || local->image.cols != 40 || local->image.rows != 30 ||
                upper->cols != 40 || upper->rows != 30) rc = 4;
            else {
                const auto* lp = local->image.data + 15 * local->image.step + 20 * 3;
                const auto* up = upper->data + 15 * upper->step + 20 * 3;
                std::printf("target=A root_owner_same=1 active_popup=B local_bgr=%u,%u,%u upstream_bgr=%u,%u,%u\n",
                            lp[0], lp[1], lp[2], up[0], up[1], up[2]);
                if (!color(lp,0,0,255) || !color(up,0,255,0)) rc = 5;
            }
            manager.inactive();
        }
    }
    if (b) DestroyWindow(b);
    if (a) DestroyWindow(a);
    if (root) DestroyWindow(root);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (dpi) SetThreadDpiAwarenessContext(dpi);
    return rc;
}
