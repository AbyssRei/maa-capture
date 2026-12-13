// Compares two actual BitBlt flags against a self-created layered window.
// This does not execute either project's complete capture pipeline.
#define NOMINMAX
#include <windows.h>
#include <cstdio>

LRESULT CALLBACK fixture_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{}; HDC dc = BeginPaint(hwnd, &paint);
        RECT bounds{}; GetClientRect(hwnd, &bounds);
        HBRUSH brush = CreateSolidBrush(GetWindowLongPtrW(hwnd, GWLP_USERDATA) ? RGB(0, 255, 0) : RGB(255, 0, 0));
        FillRect(dc, &bounds, brush); DeleteObject(brush); EndPaint(hwnd, &paint); return 0;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}
void pump() {
    ULONGLONG until = GetTickCount64() + 400;
    do { MSG msg{}; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } Sleep(2); } while (GetTickCount64() < until);
}
bool read_blit(HDC screen, int x, int y, DWORD rop, COLORREF& color) {
    HDC memory = CreateCompatibleDC(screen); if (!memory) return false;
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 1, 1);
    if (!bitmap) { DeleteDC(memory); return false; }
    HGDIOBJ previous = SelectObject(memory, bitmap);
    bool ok = previous && previous != HGDI_ERROR && BitBlt(memory, 0, 0, 1, 1, screen, x, y, rop);
    color = ok ? GetPixel(memory, 0, 0) : CLR_INVALID;
    if (previous && previous != HGDI_ERROR) SelectObject(memory, previous);
    DeleteObject(bitmap); DeleteDC(memory);
    return ok && color != CLR_INVALID;
}
int main() {
    auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{}; cls.hInstance = GetModuleHandleW(nullptr); cls.lpfnWndProc = fixture_proc; cls.lpszClassName = L"MwsLayeredBlitAudit";
    if (!RegisterClassW(&cls)) return 2;
    POINT point{0, 0}; HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{}; info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return 3;
    const int x = info.rcWork.left + 60, y = info.rcWork.top + 60;
    HWND base = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"base", WS_POPUP, x, y, 100, 80, nullptr, nullptr, cls.hInstance, nullptr);
    HWND overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        cls.lpszClassName, L"layer", WS_POPUP, x + 25, y + 20, 50, 40, nullptr, nullptr, cls.hInstance, nullptr);
    if (!base || !overlay) { if (base) DestroyWindow(base); if (overlay) DestroyWindow(overlay); return 4; }
    SetWindowLongPtrW(overlay, GWLP_USERDATA, 1);
    if (!SetLayeredWindowAttributes(overlay, 0, 255, LWA_ALPHA)) { DestroyWindow(overlay); DestroyWindow(base); return 5; }
    ShowWindow(base, SW_SHOWNOACTIVATE); UpdateWindow(base);
    ShowWindow(overlay, SW_SHOWNOACTIVATE); UpdateWindow(overlay); pump();
    HDC screen = GetDC(nullptr); COLORREF direct = CLR_INVALID, plain = CLR_INVALID, layered = CLR_INVALID;
    bool ok = false;
    if (screen) {
        direct = GetPixel(screen, x + 50, y + 40);
        ok = read_blit(screen, x + 50, y + 40, SRCCOPY, plain) && read_blit(screen, x + 50, y + 40, SRCCOPY | CAPTUREBLT, layered);
        ReleaseDC(nullptr, screen);
    }
    std::printf("desktop=%06lx SRCCOPY=%06lx SRCCOPY_CAPTBLT=%06lx green=%06lx valid=%d\n",
        static_cast<unsigned long>(direct), static_cast<unsigned long>(plain), static_cast<unsigned long>(layered),
        static_cast<unsigned long>(RGB(0, 255, 0)), ok);
    DestroyWindow(overlay); DestroyWindow(base); UnregisterClassW(cls.lpszClassName, cls.hInstance);
    if (dpi) SetThreadDpiAwarenessContext(dpi);
    if (!ok) return 6;
    if (direct != RGB(0, 255, 0)) return 77;
    return 0;
}
