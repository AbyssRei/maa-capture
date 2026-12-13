#include "maa-capture/Windows/PseudoMinimizeHelper.h"
#include "maa-capture/Logger.h"
#include "WindowStateTransaction.hpp"
#include <map>
#include <mutex>
#include <iostream>

// Run the real helper with a synthetic window and Win32 boundaries. No real
// window is changed. Initial style write succeeds; opacity and both rollback
// attempts fail; only then is restoration permitted to succeed.
static DWORD fake_error = 0;
static LONG_PTR style = 8;
static HANDLE property = nullptr;
static int style_writes = 0, alpha_writes = 0, show_calls = 0;
static bool permit_rollback = false, iconic = true, permit_alpha = false;
static DWORD FakeGetWindowThreadProcessId(HWND, LPDWORD pid) { *pid = 42; return 7; }
static HANDLE FakeOpenProcess(DWORD, BOOL, DWORD) { return reinterpret_cast<HANDLE>(2); }
static BOOL FakeGetProcessTimes(HANDLE, LPFILETIME created, LPFILETIME, LPFILETIME, LPFILETIME) { created->dwLowDateTime = 123; return TRUE; }
static BOOL FakeCloseHandle(HANDLE) { return TRUE; }
static DWORD FakeGetLastError() { return fake_error; }
static void FakeSetLastError(DWORD value) { fake_error = value; }
static HANDLE FakeGetPropW(HWND, LPCWSTR) { return property; }
static BOOL FakeSetPropW(HWND, LPCWSTR, HANDLE value) { property = value; return TRUE; }
static HANDLE FakeRemovePropW(HWND, LPCWSTR) { auto old = property; property = nullptr; return old; }
static LONG_PTR FakeGetWindowLongPtrW(HWND, int) { return style; }
static LONG_PTR FakeSetWindowLongPtrW(HWND, int, LONG_PTR value) {
    ++style_writes;
    if (style_writes > 1 && !permit_rollback) { fake_error = ERROR_ACCESS_DENIED; return 0; }
    const auto old = style; style = value; return old;
}
static BOOL FakeGetLayeredWindowAttributes(HWND, COLORREF* color, BYTE* alpha, DWORD* flags) {
    if (!permit_alpha) return FALSE;
    *color = 0; *alpha = 0; *flags = LWA_ALPHA; return TRUE;
}
static BOOL FakeSetLayeredWindowAttributes(HWND, COLORREF, BYTE, DWORD) {
    ++alpha_writes; if (permit_alpha) return TRUE; fake_error = ERROR_ACCESS_DENIED; return FALSE;
}
static BOOL FakeGetLastInputInfo(PLASTINPUTINFO info) { info->dwTime = 1; return TRUE; }
static BOOL FakeShowWindow(HWND, int command) { ++show_calls; iconic = command == SW_MINIMIZE || command == SW_SHOWMINNOACTIVE; return TRUE; }
static HWND FakeGetForegroundWindow() { return nullptr; }
static BOOL FakeIsIconic(HWND) { return iconic; }

#define GetWindowThreadProcessId FakeGetWindowThreadProcessId
#define OpenProcess FakeOpenProcess
#define GetProcessTimes FakeGetProcessTimes
#define CloseHandle FakeCloseHandle
#define GetLastError FakeGetLastError
#define SetLastError FakeSetLastError
#define GetPropW FakeGetPropW
#define SetPropW FakeSetPropW
#define RemovePropW FakeRemovePropW
#define GetWindowLongPtrW FakeGetWindowLongPtrW
#define SetWindowLongPtrW FakeSetWindowLongPtrW
#define GetLayeredWindowAttributes FakeGetLayeredWindowAttributes
#define SetLayeredWindowAttributes FakeSetLayeredWindowAttributes
#define GetLastInputInfo FakeGetLastInputInfo
#define ShowWindow FakeShowWindow
#define GetForegroundWindow FakeGetForegroundWindow
#define IsIconic FakeIsIconic
#include "../../source/Windows/PseudoMinimizeHelper.cpp"

#ifndef MWS_MANAGER_HELPER_FIXTURE
int main() {
    mws::PseudoMinimizeHelper helper(reinterpret_cast<HWND>(1));
    if (!helper.start()) return 1;
    if (helper.ensure_not_minimized() || style_writes != 2 || alpha_writes != 1 || show_calls != 0) return 2;
    if (helper.stop() || style_writes != 3 || !iconic) return 3;
    if (!helper.start() || !helper.ensure_not_minimized()) return 4;
    if (!helper.is_pseudo_minimized() || style_writes != 3 || alpha_writes != 1 || show_calls != 0 || !iconic) return 5;
    permit_rollback = true;
    if (!helper.stop() || style != 8 || property || !iconic) return 6;
    std::cout << "Real helper: after failed apply and cleanup, retry reports pseudo-minimized while window remains iconic; later cleanup restores style\n";
}
#endif
