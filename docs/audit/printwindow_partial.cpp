#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/NoWarningCV.hpp"
#include "MaaUtils/Logger.h"
#include <optional>
#include <cstdio>
#include <cstring>

// No actual Win32 objects are used. Track which fake bitmap is selected and
// inject a line count or failed deselection into the real extracted methods.
static HWND window_handle = reinterpret_cast<HWND>(1);
static HWND popup_handle = reinterpret_cast<HWND>(6);
static HDC dc_handle = reinterpret_cast<HDC>(2), memory_handle = reinterpret_cast<HDC>(3);
static HBITMAP bitmap_handle = reinterpret_cast<HBITMAP>(4);
static HGDIOBJ original_handle = reinterpret_cast<HGDIOBJ>(5);
static bool selected = false, fail_deselect = false, selected_during_read = false, deleted_while_selected = false;
static int returned_lines = 0, select_calls = 0;
static int print_calls = 0;
static unsigned char fill_value = 0x7f;
static bool popup_enabled = false, fail_popup_print = false, fail_position = false;
static BOOL FakeIsWindow(HWND) { return TRUE; }
static HWND FakeGetAncestor(HWND, UINT) { return window_handle; }
static HWND FakeGetLastActivePopup(HWND) { return popup_enabled ? popup_handle : window_handle; }
static BOOL FakeIsWindowVisible(HWND) { return TRUE; }
static BOOL FakeClientToScreen(HWND, POINT* point) { *point = {0, 0}; return !fail_position; }
static BOOL FakeGetClientRect(HWND, RECT* r) { *r = {0, 0, 3, 2}; return TRUE; }
static HDC FakeGetDC(HWND) { return dc_handle; }
static HDC FakeCreateCompatibleDC(HDC) { return memory_handle; }
static HBITMAP FakeCreateCompatibleBitmap(HDC, int, int) { return bitmap_handle; }
static HGDIOBJ FakeSelectObject(HDC, HGDIOBJ object) {
    ++select_calls;
    if (object == bitmap_handle) { selected = true; return original_handle; }
    if (object == original_handle && fail_deselect) return nullptr;
    selected = false; return bitmap_handle;
}
static BOOL FakePrintWindow(HWND target, HDC, UINT) {
    ++print_calls; fill_value = target == popup_handle ? 0x3c : 0x7f;
    return !(target == popup_handle && fail_popup_print);
}
static int FakeGetDIBits(HDC, HBITMAP, UINT, UINT count, void* dest, BITMAPINFO*, UINT) {
    selected_during_read = selected;
    if (returned_lines > 0) std::memset(dest, fill_value, size_t(3 * 4 * returned_lines));
    return returned_lines <= int(count) ? returned_lines : 0;
}
static BOOL FakeDeleteObject(HGDIOBJ) { deleted_while_selected = selected; return !selected; }
static BOOL FakeDeleteDC(HDC) { selected = false; return TRUE; }
static int FakeReleaseDC(HWND, HDC) { return 1; }
#define IsWindow FakeIsWindow
#define GetAncestor FakeGetAncestor
#define GetLastActivePopup FakeGetLastActivePopup
#define IsWindowVisible FakeIsWindowVisible
#define ClientToScreen FakeClientToScreen
#define GetClientRect FakeGetClientRect
#define GetDC FakeGetDC
#define CreateCompatibleDC FakeCreateCompatibleDC
#define CreateCompatibleBitmap FakeCreateCompatibleBitmap
#define SelectObject FakeSelectObject
#define PrintWindow FakePrintWindow
#define GetDIBits FakeGetDIBits
#define DeleteObject FakeDeleteObject
#define DeleteDC FakeDeleteDC
#define ReleaseDC FakeReleaseDC

namespace upstream_probe {
inline cv::Mat bgra_to_bgr(const cv::Mat& src) { cv::Mat dst; cv::cvtColor(src, dst, cv::COLOR_BGRA2BGR); return dst; }
struct PrintWindowScreencap {
    HWND hwnd_ = window_handle;
    std::optional<cv::Mat> screencap();
    std::optional<cv::Mat> capture_window(HWND);
};
}
namespace local_probe {
using mws::Image;
using mws::bgra_to_bgr;
struct PrintWindowScreencap { std::optional<Image> capture_window(HWND); };
}
#include "printwindow_extracted.inc"

static void reset(int lines, bool fail = false) {
    selected = selected_during_read = deleted_while_selected = false;
    fail_deselect = fail; returned_lines = lines; select_calls = print_calls = 0;
    popup_enabled = fail_popup_print = fail_position = false;
}
int main() {
    upstream_probe::PrintWindowScreencap upstream;
    local_probe::PrintWindowScreencap local;
    reset(0); if (upstream.capture_window(window_handle)) return 1;
    reset(0); if (local.capture_window(window_handle)) return 2;
    reset(1); auto partial_upstream = upstream.capture_window(window_handle);
    if (!partial_upstream || !selected_during_read) return 3;
    reset(1); if (local.capture_window(window_handle) || selected_during_read) return 4;
    reset(2); if (!upstream.capture_window(window_handle) || !selected_during_read) return 5;
    reset(2); if (!local.capture_window(window_handle) || selected_during_read) return 6;
    reset(2, true); auto deselect_failed = local.capture_window(window_handle);
    if (!deselect_failed || !selected_during_read || !deleted_while_selected || select_calls != 2) return 7;
    reset(2); auto main_only = upstream.screencap();
    if (!main_only || main_only->data[0] != 0x7f || print_calls != 1) return 8;
    reset(2); popup_enabled = true; fail_popup_print = true;
    auto popup_failed = upstream.screencap();
    if (!popup_failed || popup_failed->data[0] != 0x7f || print_calls != 2) return 9;
    reset(2); popup_enabled = true; fail_position = true;
    auto position_failed = upstream.screencap();
    if (!position_failed || position_failed->data[0] != 0x7f || print_calls != 2) return 10;
    reset(2); popup_enabled = true;
    auto composite = upstream.screencap();
    if (!composite || composite->data[0] != 0x3c || print_calls != 2) return 11;
    std::puts("Zero rows: both fail; partial: upstream succeeds, local fails; full: both succeed");
    std::puts("Injected local deselection failure: selected during read, returned success, attempted delete while selected");
    std::puts("Upstream: failed popup capture or position returns main-only image; successful popup is composited");
}
