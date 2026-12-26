#include "maa-capture/Windows/GdiScreencap.h"
#include "maa-capture/Windows/PrintWindowScreencap.h"
#include "maa-capture/Windows/ScreenDCScreencap.h"
#include <cstdio>
#include <cstring>

// Substitute the Win32 boundary only, so no windows or desktop pixels are used.
namespace {
const HWND window = reinterpret_cast<HWND>(1);
const HDC source_dc = reinterpret_cast<HDC>(2), memory_dc = reinterpret_cast<HDC>(3);
const HBITMAP bitmap = reinterpret_cast<HBITMAP>(4);
const HGDIOBJ stock_bitmap = reinterpret_cast<HGDIOBJ>(5);

struct State {
    HGDIOBJ select_failure = nullptr, restore_failure = nullptr;
    bool fail_restore = false, fail_cleanup_restore = true, restore_failed = false;
    bool fail_delete_dc = false, selected = false, short_read = false;
    bool read = false, read_selected = false, deleted = false, delete_selected = false;
    bool dc_deleted = false, source_released = false;
    DWORD last_error = ERROR_SUCCESS;
} state;

HDC test_get_dc(HWND) { return source_dc; }
HDC test_create_dc(HDC) { return memory_dc; }
HBITMAP test_create_bitmap(HDC, int, int) { return bitmap; }
HGDIOBJ test_select_object(HDC, HGDIOBJ object) {
    if (object == bitmap) {
        if (state.select_failure) { state.last_error = ERROR_INVALID_HANDLE; return state.select_failure; }
        state.selected = true;
        return stock_bitmap;
    }
    if (object != stock_bitmap || (state.fail_restore && (!state.restore_failed || state.fail_cleanup_restore))) {
        state.restore_failed = true;
        state.last_error = ERROR_INVALID_HANDLE;
        return state.restore_failure;
    }
    state.selected = false;
    return bitmap;
}
BOOL test_delete_dc(HDC) {
    state.last_error = ERROR_ACCESS_DENIED;
    if (state.fail_delete_dc) return FALSE;
    state.dc_deleted = true;
    state.selected = false;
    return TRUE;
}
BOOL test_delete_object(HGDIOBJ) {
    state.delete_selected = state.selected;
    state.deleted = !state.selected;
    return state.deleted;
}
int test_release_dc(HWND, HDC) { state.source_released = true; return 1; }
int test_get_dibits(HDC, HBITMAP, UINT, UINT lines, void* output, BITMAPINFO*, UINT) {
    state.read = true;
    state.read_selected = state.selected;
    const unsigned char pixel[] = {9, 27, 81, 255};
    std::memcpy(output, pixel, sizeof(pixel));
    return state.short_read ? 0 : lines;
}
BOOL test_get_rect(HWND, RECT* out) { *out = {0, 0, 1, 1}; return TRUE; }
BOOL test_origin(HWND, POINT* point) { *point = {0, 0}; return TRUE; }
BOOL test_is_window(HWND) { return TRUE; }
HWND test_foreground() { return window; }
BOOL test_bitblt(HDC, int, int, int, int, HDC, int, int, DWORD) { return TRUE; }
BOOL test_print_window(HWND, HDC, UINT) { return TRUE; }
DWORD test_last_error() { return state.last_error; }
void test_set_last_error(DWORD error) { state.last_error = error; }
}

#define GetDC test_get_dc
#define CreateCompatibleDC test_create_dc
#define CreateCompatibleBitmap test_create_bitmap
#define SelectObject test_select_object
#define DeleteDC test_delete_dc
#define DeleteObject test_delete_object
#define ReleaseDC test_release_dc
#define GetDIBits test_get_dibits
#define GetClientRect test_get_rect
#define GetWindowRect test_get_rect
#define ClientToScreen test_origin
#define IsWindow test_is_window
#define GetForegroundWindow test_foreground
#define BitBlt test_bitblt
#define PrintWindow test_print_window
#define GetLastError test_last_error
#define SetLastError test_set_last_error
#include "../source/Windows/GdiScreencap.cpp"
#include "../source/Windows/ScreenDCScreencap.cpp"
#include "../source/Windows/PrintWindowScreencap.cpp"
#undef SetLastError
#undef GetLastError
#undef PrintWindow
#undef BitBlt
#undef GetForegroundWindow
#undef IsWindow
#undef ClientToScreen
#undef GetWindowRect
#undef GetClientRect
#undef GetDIBits
#undef ReleaseDC
#undef DeleteObject
#undef DeleteDC
#undef SelectObject
#undef CreateCompatibleBitmap
#undef CreateCompatibleDC
#undef GetDC

static bool check(bool result, const char* backend, const char* scenario) {
    if (!result) std::fprintf(stderr, "%s: %s failed (read=%d frame bitmap deleted=%d while selected=%d)\n",
                              backend, scenario, state.read, state.deleted, state.delete_selected);
    return result;
}

template<class Backend> static bool readback(const char* name, uint64_t method) {
    const auto target = mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(window), MAA_WS_PLATFORM_WINDOWS);
    bool ok = true;
    state = {};
    Backend success(target);
    const auto frame = success.capture_image();
    ok &= check(frame && frame->rows == 1 && frame->cols == 1 && frame->channels() == 3 &&
                   frame->data[0] == 9 && frame->data[1] == 27 && frame->data[2] == 81 &&
                   state.read && !state.read_selected && state.deleted && !state.delete_selected && state.dc_deleted && state.source_released,
               name, "successful readback");
    state = {};
    state.short_read = true;
    Backend short_read(target);
    ok &= check(!short_read.capture_image() && state.read && !state.read_selected && state.deleted && state.dc_deleted && state.source_released,
               name, "incomplete readback");
    state = {};
    state.fail_restore = true;
    state.fail_cleanup_restore = false;
    state.fail_delete_dc = true;
    Backend restored_on_cleanup(target);
    ok &= check(!restored_on_cleanup.capture_image() && !state.read && state.deleted && !state.delete_selected &&
                   state.source_released && restored_on_cleanup.last_error().native_code == ERROR_INVALID_HANDLE,
               name, "cleanup restores bitmap without publishing");
    for (const auto result : {HGDIOBJ(nullptr), HGDI_ERROR}) {
        for (const bool fail_dc : {false, true}) {
            state = {};
            state.fail_restore = true;
            state.restore_failure = result;
            state.fail_delete_dc = fail_dc;
            Backend failure(target);
            const auto rejected = failure.capture_image();
            const auto& error = failure.last_error();
            ok &= check(!rejected && !state.read && !state.delete_selected && state.deleted == !fail_dc &&
                           state.dc_deleted == !fail_dc && state.source_released &&
                           error.code == MAA_WS_CAPTURE_FAILED && error.stage == MAA_WS_STAGE_CAPTURE &&
                           error.method == method && error.native_code == ERROR_INVALID_HANDLE &&
                           std::strcmp(error.native_domain, "Win32") == 0,
                       name, fail_dc ? "failed restore and DC teardown" : "failed restore");
        }
    }
    state = {};
    state.select_failure = HGDI_ERROR;
    Backend no_bitmap(target);
    const auto rejected = no_bitmap.capture_image();
    ok &= check(!rejected && !state.read && state.deleted && !state.delete_selected && state.dc_deleted && state.source_released,
               name, "initial selection failed");
    return ok;
}

int main() {
    bool ok = readback<mws::GdiScreencap>("GDI", MAA_WS_METHOD_GDI);
    ok &= readback<mws::ScreenDCScreencap>("ScreenDC", MAA_WS_METHOD_SCREENDC);
    ok &= readback<mws::PrintWindowScreencap>("PrintWindow", MAA_WS_METHOD_PRINTWINDOW);
    if (ok) std::puts("GDI, ScreenDC and PrintWindow reject an unsuccessful bitmap restore and preserve the original error.");
    return ok ? 0 : 1;
}
