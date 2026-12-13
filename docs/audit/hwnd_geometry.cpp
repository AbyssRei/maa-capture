// Exact upstream/local helper functions with simulated Win32 geometry.
#include <cstdint>
#include <cstdio>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogInfo Log()
#define VAR(x) (x)
using LONG = int32_t;
struct RECT { LONG left = 0, top = 0, right = 0, bottom = 0; };
struct POINT { LONG x = 0, y = 0; };
struct MONITORINFO { uint32_t cbSize = 0; RECT rcMonitor, rcWork; };
struct Window { RECT rect; int changes = 0; };
using HWND = Window*;
using HMONITOR = void*;
constexpr int GWL_STYLE = -16, MONITOR_DEFAULTTONEAREST = 2;
constexpr uint32_t WS_POPUP = 0x80000000u, SWP_NOZORDER = 4, SWP_NOACTIVATE = 16, SWP_ASYNCWINDOWPOS = 0x4000;
static bool IsWindow(HWND w) { return w; }
static bool IsZoomed(HWND) { return false; }
static bool IsIconic(HWND) { return false; }
static HMONITOR MonitorFromWindow(HWND, int) { return reinterpret_cast<void*>(1); }
static bool GetMonitorInfo(HMONITOR, MONITORINFO* info) {
    info->rcMonitor = {0, 0, 1920, 1080}; info->rcWork = {0, 0, 1920, 1040}; return true;
}
static bool GetWindowRect(HWND w, RECT* result) { *result = w->rect; return true; }
static bool GetClientRect(HWND w, RECT* result) { *result = {0, 0, w->rect.right-w->rect.left, w->rect.bottom-w->rect.top}; return true; }
static bool ClientToScreen(HWND w, POINT* p) { p->x += w->rect.left; p->y += w->rect.top; return true; }
static uint32_t GetWindowLongPtr(HWND, int) { return WS_POPUP; }
static bool EqualRect(const RECT* a, const RECT* b) {
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
static bool SetWindowPos(HWND w, void*, int x, int y, int width, int height, uint32_t) {
    ++w->changes; w->rect = {x, y, x+width, y+height}; return true;
}
#include "hwnd_geometry_extracted.inc"

static bool run(const char* label, RECT start, int expected_upper, int expected_local) {
    Window upper {start}, local_window {start};
    bool u = upstream::ensure_window_on_screen(&upper);
    bool l = local::ensure_window_on_screen(&local_window);
    std::printf("%s upper_ok=%d changes=%d rect=%d,%d,%d,%d local_ok=%d changes=%d rect=%d,%d,%d,%d\n", label,
        u, upper.changes, upper.rect.left, upper.rect.top, upper.rect.right, upper.rect.bottom,
        l, local_window.changes, local_window.rect.left, local_window.rect.top, local_window.rect.right, local_window.rect.bottom);
    return u && l && upper.changes == expected_upper && local_window.changes == expected_local;
}
int main() {
    return run("exact_fullscreen", {0, 0, 1920, 1080}, 0, 0) &&
           run("four_pixel_inset", {4, 4, 1916, 1076}, 1, 0) &&
           run("window_over_work_area", {100, 1000, 200, 1080}, 1, 0) ? 0 : 1;
}
