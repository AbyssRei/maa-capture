// Directly executes the four extracted source methods with synthetic GDI calls.
#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/NoWarningCV.hpp"
#include "MaaUtils/Logger.h"
#include "maa-capture/CaptureTypes.hpp"
#include <optional>
#include <cstdio>
#include <cstring>

static HWND window_handle = reinterpret_cast<HWND>(1);
static HDC dc_handle = reinterpret_cast<HDC>(2), memory_handle = reinterpret_cast<HDC>(3);
static HBITMAP bitmap_handle = reinterpret_cast<HBITMAP>(4);
static HGDIOBJ original_handle = reinterpret_cast<HGDIOBJ>(5);
static int returned_lines, returned_bytes, select_calls;
static bool selected, fail_deselect, selected_during_read, deleted_while_selected, bitmap24;
static DWORD blit_rop;
static HDC FakeGetDC(HWND) { return dc_handle; }
static HDC FakeCreateCompatibleDC(HDC) { return memory_handle; }
static HBITMAP FakeCreateCompatibleBitmap(HDC, int, int) { return bitmap_handle; }
static HGDIOBJ FakeSelectObject(HDC, HGDIOBJ object) {
    ++select_calls;
    if (object == bitmap_handle) { selected = true; return original_handle; }
    if (fail_deselect) return nullptr;
    selected = false; return bitmap_handle;
}
static BOOL FakeBitBlt(HDC, int, int, int, int, HDC, int, int, DWORD rop) { blit_rop = rop; return TRUE; }
static LONG FakeGetBitmapBits(HBITMAP, LONG count, void* dest) {
    selected_during_read = selected;
    if (bitmap24) {
        const unsigned char values[] = {0,0,255,0,255,0};
        std::memcpy(dest, values, sizeof(values));
    } else if (returned_bytes > 0 && returned_bytes <= count) std::memset(dest, 0x7f, size_t(returned_bytes));
    return returned_bytes;
}
static int FakeGetDIBits(HDC, HBITMAP, UINT, UINT count, void* dest, BITMAPINFO*, UINT) {
    selected_during_read = selected;
    if (bitmap24) {
        const unsigned char values[] = {0,0,255,0,0,255,0,0};
        std::memcpy(dest, values, sizeof(values));
    } else if (returned_lines > 0 && returned_lines <= int(count)) std::memset(dest, 0x7f, size_t(3 * 4 * returned_lines));
    return returned_lines;
}
static BOOL FakeDeleteObject(HGDIOBJ) { deleted_while_selected = selected; return !selected; }
static BOOL FakeDeleteDC(HDC) { selected = false; return TRUE; }
static int FakeReleaseDC(HWND, HDC) { return 1; }
static BOOL FakeGetWindowRect(HWND, RECT* r) { *r = bitmap24 ? RECT{0,0,2,1} : RECT{0,0,3,2}; return TRUE; }
static BOOL FakeGetClientRect(HWND, RECT* r) { *r = bitmap24 ? RECT{0,0,2,1} : RECT{0,0,3,2}; return TRUE; }
static BOOL FakeClientToScreen(HWND, POINT* p) { *p = {0, 0}; return TRUE; }
static std::pair<int, int> window_size(HWND) { return bitmap24 ? std::pair{2,1} : std::pair{3,2}; }
static bool ensure_foreground_with_cooldown(HWND) { return true; }
static bool ensure_window_on_screen(HWND) { return true; }
#define GetDC FakeGetDC
#define CreateCompatibleDC FakeCreateCompatibleDC
#define CreateCompatibleBitmap FakeCreateCompatibleBitmap
#define SelectObject FakeSelectObject
#define BitBlt FakeBitBlt
#define GetBitmapBits FakeGetBitmapBits
#define GetDIBits FakeGetDIBits
#define DeleteObject FakeDeleteObject
#define DeleteDC FakeDeleteDC
#define ReleaseDC FakeReleaseDC
#define GetWindowRect FakeGetWindowRect
#define GetClientRect FakeGetClientRect
#define ClientToScreen FakeClientToScreen

namespace upstream_probe {
inline cv::Mat bgra_to_bgr(const cv::Mat& src) { cv::Mat dst; cv::cvtColor(src, dst, cv::COLOR_BGRA2BGR); return dst; }
struct GdiScreencap { HWND hwnd_ = window_handle; std::optional<cv::Mat> screencap(); };
struct ScreenDCScreencap { HWND hwnd_ = window_handle; std::optional<cv::Mat> screencap(); };
}
namespace local_probe {
using mws::Image;
using mws::bgra_to_bgr;
using mws::capture_error;
struct GdiScreencap { HWND hwnd_ = window_handle; MaaWSError error_ {}; uint64_t method_ = 1; std::optional<Image> capture_image(); };
struct ScreenDCScreencap { HWND hwnd_ = window_handle; MaaWSError error_ {}; uint64_t method_ = 32; std::optional<Image> capture_image(); };
}
#include "gdi_partial_extracted.inc"

static void reset(int bytes, int lines, bool fail = false) {
    returned_bytes = bytes; returned_lines = lines; select_calls = 0; blit_rop = 0;
    selected = selected_during_read = deleted_while_selected = bitmap24 = false; fail_deselect = fail;
}
template<class Upper, class Local> bool check(const char* name) {
    Upper upper; Local local;
    reset(0, 0); if (upper.screencap()) return false;
    reset(0, 0); if (local.capture_image()) return false;
    reset(12, 1); auto partial = upper.screencap();
    if (!partial || partial->data[0] != 0x7f || !selected_during_read) return false;
    reset(12, 1); if (local.capture_image() || selected_during_read) return false;
    reset(24, 2); if (!upper.screencap() || blit_rop != SRCCOPY || (blit_rop & CAPTUREBLT)) return false;
    reset(24, 2); if (!local.capture_image() || blit_rop != SRCCOPY || (blit_rop & CAPTUREBLT)) return false;
    reset(24, 2, true); auto failed_deselect = local.capture_image();
    if (!failed_deselect || !selected_during_read || !deleted_while_selected || select_calls != 2) return false;
    reset(6, 1); bitmap24 = true; auto upper24 = upper.screencap();
    reset(6, 1); bitmap24 = true; auto local24 = local.capture_image();
    if (!upper24 || !local24 || upper24->data[3] != 255 || upper24->data[4] != 0 ||
        local24->data[3] != 0 || local24->data[4] != 255 || local24->data[5] != 0) return false;
    std::printf("%s: zero both fail; partial upper success/local fail; full both succeed; deselection failure still succeeds\n", name);
    std::printf("%s: 24-bit source simulated, upper second pixel differs from normalized local second pixel\n", name);
    std::printf("%s: both extracted methods pass SRCCOPY without CAPTUREBLT\n", name);
    return true;
}
int main() {
    return check<upstream_probe::GdiScreencap, local_probe::GdiScreencap>("GDI") &&
           check<upstream_probe::ScreenDCScreencap, local_probe::ScreenDCScreencap>("ScreenDC") ? 0 : 1;
}
