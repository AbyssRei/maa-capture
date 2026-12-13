#include "maa-capture/Windows/PseudoMinimizeHelper.h"
#include "maa-capture/Logger.h"
#include "WindowStateTransaction.hpp"
#include <iostream>
#include <map>
#include <mutex>
#include <thread>

// All Win32 operations below are synthetic; no desktop window is touched.
static HWND target = reinterpret_cast<HWND>(1);
static HWND other = reinterpret_cast<HWND>(2);
static HWND foreground = other;
static DWORD fake_error = 0;
static LONG_PTR style = 8;
static HANDLE property = nullptr;
static bool iconic = true;
static DWORD input_time = 1;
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
static LONG_PTR FakeSetWindowLongPtrW(HWND, int, LONG_PTR value) { auto old = style; style = value; return old; }
static BOOL FakeGetLayeredWindowAttributes(HWND, COLORREF* color, BYTE* alpha, DWORD* flags) { *color = 0; *alpha = 0; *flags = LWA_ALPHA; return TRUE; }
static BOOL FakeSetLayeredWindowAttributes(HWND, COLORREF, BYTE, DWORD) { return TRUE; }
static BOOL FakeGetLastInputInfo(PLASTINPUTINFO info) { info->dwTime = input_time; return TRUE; }
static BOOL FakeShowWindow(HWND, int command) { iconic = command == SW_MINIMIZE || command == SW_SHOWMINNOACTIVE; return TRUE; }
static HWND FakeGetForegroundWindow() { return foreground; }
static BOOL FakeIsIconic(HWND) { return iconic; }
static BOOL FakeIsWindow(HWND) { return TRUE; }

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
#undef GetWindowLongPtr
#undef SetWindowLongPtr
#define GetWindowLongPtr FakeGetWindowLongPtrW
#define SetWindowLongPtr FakeSetWindowLongPtrW
#define GetLayeredWindowAttributes FakeGetLayeredWindowAttributes
#define SetLayeredWindowAttributes FakeSetLayeredWindowAttributes
#define GetLastInputInfo FakeGetLastInputInfo
#define ShowWindow FakeShowWindow
#define GetForegroundWindow FakeGetForegroundWindow
#define IsIconic FakeIsIconic
#define IsWindow FakeIsWindow
#include "../../source/Windows/PseudoMinimizeHelper.cpp"

// The monitor body is extracted unchanged into a single synchronous call.
// This exercises its condition without creating the upstream data race.
class PseudoMinimizeHelper {
public:
    HWND hwnd_ = target;
    bool running_ = true, pseudo_minimized_ = false, had_layered_style_ = false;
    LONG_PTR original_ex_style_ = 8;
    BYTE original_alpha_ = 255;
    std::thread monitor_thread_;
    void stop();
    void ensure_not_minimized();
    void apply_pseudo_minimize();
    void revert_pseudo_minimize();
    void monitor_once();
};
#include "pseudo_minimize_extracted.inc"

static void reset(HWND fg) { style = 8; fake_error = 0; property = nullptr; iconic = true; foreground = fg; input_time = 1; }
static bool layered() { return (style & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT); }

int main() {
    mws::g_log_sink = nullptr;
    reset(other);
    {
        mws::PseudoMinimizeHelper local(target);
        if (!local.start() || !local.ensure_not_minimized() || !layered() || iconic) return 1;
        foreground = target;
        // With no API observation, the local state does not self-restore.
        if (!layered()) return 2;
        if (!local.ensure_not_minimized() || layered() || local.is_pseudo_minimized() || iconic) return 3;
        if (!local.stop() || property) return 4;
    }
    reset(other);
    {
        PseudoMinimizeHelper upstream;
        upstream.ensure_not_minimized();
        if (!upstream.pseudo_minimized_ || !layered() || iconic) return 5;
        foreground = target;
        upstream.monitor_once();
        if (upstream.pseudo_minimized_ || layered() || iconic) return 6;
        upstream.stop();
    }
    reset(target);
    {
        mws::PseudoMinimizeHelper local(target);
        if (!local.start() || !local.ensure_not_minimized() || !layered() || iconic) return 7;
        if (!local.ensure_not_minimized() || !layered() || !local.is_pseudo_minimized()) return 8;
        if (!local.stop() || layered() || !iconic || property) return 9;
    }
    reset(target);
    {
        PseudoMinimizeHelper upstream;
        upstream.ensure_not_minimized();
        upstream.monitor_once();
        if (upstream.pseudo_minimized_ || layered() || iconic) return 10;
        upstream.stop();
    }
    std::cout << "Synthetic foreground change: upstream monitor iteration restores; local restores at next observation.\n"
              << "Synthetic foreground already target, no input change: upstream restores; local observation retains lease.\n";
}
