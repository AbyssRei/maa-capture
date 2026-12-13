#include <cstdint>
#include <iostream>
#include <thread>
#include "MaaUtils/Logger.h"
#include "WindowStateTransaction.hpp"

using HWND = void*;
using LONG_PTR = intptr_t;
using DWORD = uint32_t;
using BYTE = uint8_t;
constexpr LONG_PTR WS_EX_LAYERED = 1, WS_EX_TRANSPARENT = 2;
constexpr int GWL_EXSTYLE = -20, SW_SHOWNOACTIVATE = 4, SW_MINIMIZE = 6;
constexpr DWORD LWA_ALPHA = 2;
LONG_PTR fake_style = 8;
DWORD fake_error = 0;
int fake_shows = 0, fake_style_writes = 0;
void SetLastError(DWORD value) { fake_error = value; }
DWORD GetLastError() { return fake_error; }
bool IsWindow(HWND) { return true; }
bool IsIconic(HWND) { return true; }
LONG_PTR GetWindowLongPtr(HWND, int) { return fake_style; }
LONG_PTR SetWindowLongPtr(HWND, int, LONG_PTR value) {
    auto old = fake_style; fake_style = value; ++fake_style_writes; return old;
}
bool SetLayeredWindowAttributes(HWND, uint32_t, BYTE, DWORD) { fake_error = 5; return false; }
bool ShowWindow(HWND, int) { ++fake_shows; return true; }

class PseudoMinimizeHelper {
public:
    HWND hwnd_ = reinterpret_cast<HWND>(1);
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
HWND GetForegroundWindow() { return nullptr; }
#include "pseudo_minimize_extracted.inc"

struct FakeOps : mws::detail::WindowStateOps {
    uint64_t style = 8;
    int writes = 0, shows = 0;
    bool fail_rollback = false;
    bool valid() override { return true; }
    bool read_style(uint64_t& out) override { out = style; return true; }
    bool write_style(uint64_t value) override {
        ++writes;
        if (fail_rollback && writes > 1) return false;
        style = value; return true;
    }
    bool read_layered(mws::detail::LayeredAttributes&) override { return false; }
    bool write_layered(const mws::detail::LayeredAttributes&) override { return false; }
    bool show(bool) override { ++shows; return true; }
    bool user_restored() override { return false; }
    bool conflict() override { return false; }
};

int main() {
    PseudoMinimizeHelper upstream;
    upstream.ensure_not_minimized();
    if (fake_style != 11 || upstream.pseudo_minimized_ || fake_style_writes != 1 || fake_shows) return 1;
    upstream.stop();
    if (fake_style != 11 || upstream.pseudo_minimized_ || fake_style_writes != 1 || fake_shows) return 2;
    FakeOps local;
    mws::detail::WindowStateTransaction transaction(WS_EX_LAYERED, WS_EX_TRANSPARENT, LWA_ALPHA);
    if (transaction.apply(local) || local.style != 8 || transaction.modified() || local.writes != 2 || local.shows) return 3;
    FakeOps failed_rollback;
    failed_rollback.fail_rollback = true;
    mws::detail::WindowStateTransaction partial(WS_EX_LAYERED, WS_EX_TRANSPARENT, LWA_ALPHA);
    if (partial.apply(failed_rollback) || !partial.modified() || failed_rollback.style != 11 || failed_rollback.shows) return 4;
    if (!partial.observe(failed_rollback) || !partial.apply(failed_rollback) || failed_rollback.writes != 2 || failed_rollback.shows) return 5;
    failed_rollback.fail_rollback = false;
    if (!partial.restore(failed_rollback, true) || partial.modified() || failed_rollback.style != 8) return 6;
    std::cout << "Injected opacity write failure: upstream style=11 after stop, local style=8 after rollback\n";
    std::cout << "Local: failed rollback leaves modified=true; observe and apply then report success without completing show\n";
}
