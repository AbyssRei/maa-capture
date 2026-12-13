// Original helpers, real SetWindowPos on owned windows; foreground failure is simulated.
#define NOMINMAX
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <thread>

static int pos_calls = 0, pos_failures = 0;
static HWND simulated_foreground() { return nullptr; }
static BOOL simulated_foreground_request(HWND) { return FALSE; }
static BOOL safe_window_pos(HWND window, HWND after, int x, int y, int cx, int cy, UINT flags) {
    ++pos_calls;
    // Prevent the fixture's own visible windows from stealing focus.
    const BOOL ok = ::SetWindowPos(window, after, x, y, cx, cy, flags | SWP_NOACTIVATE);
    if (!ok) ++pos_failures;
    return ok;
}
#define GetForegroundWindow simulated_foreground
#define SetForegroundWindow simulated_foreground_request
#define SetWindowPos safe_window_pos
#include "foreground_activation_extracted.inc"
#undef GetForegroundWindow
#undef SetForegroundWindow
#undef SetWindowPos

static bool topmost(HWND window) { return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }
int main() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls {}; cls.hInstance = instance; cls.lpfnWndProc = DefWindowProcW; cls.lpszClassName = L"MwsTopmostAudit";
    if (!RegisterClassW(&cls)) return 1;
    HWND upper = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"upper",
        WS_POPUP, 70, 70, 30, 20, nullptr, nullptr, instance, nullptr);
    HWND local_window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"local",
        WS_POPUP, 120, 70, 30, 20, nullptr, nullptr, instance, nullptr);
    if (!upper || !local_window) return 2;
    const bool upper_before = topmost(upper), local_before = topmost(local_window);
    pos_calls = pos_failures = 0;
    upstream::ensure_foreground_and_topmost(upper);
    const int upper_calls = pos_calls, upper_failures = pos_failures;
    const bool upper_after = topmost(upper);
    pos_calls = pos_failures = 0;
    local::ensure_foreground_and_topmost(local_window);
    const int local_calls = pos_calls, local_failures = pos_failures;
    const bool local_after = topmost(local_window);
    std::printf("upper before=%d after=%d pos_calls=%d failures=%d; local before=%d after=%d pos_calls=%d failures=%d\n",
        upper_before, upper_after, upper_calls, upper_failures, local_before, local_after, local_calls, local_failures);
    DestroyWindow(upper); DestroyWindow(local_window); UnregisterClassW(cls.lpszClassName, instance);
    return upper_before && local_before && !upper_after && local_after && upper_calls == 3 && local_calls == 2 &&
           upper_failures == 0 && local_failures == 0 ? 0 : 3;
}
