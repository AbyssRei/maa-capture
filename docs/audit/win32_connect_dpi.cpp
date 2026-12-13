// Exact fixed upstream connect() with real thread-DPI APIs; manager dependencies are shims.
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <memory>
#include "MaaUtils/Logger.h"
#include "maa-capture/ScreencapMgr.h"

namespace upstream_probe {
struct Win32ControlUnitMgr {
    bool connected_ = false, init_result = true;
    std::shared_ptr<int> screencap_, mouse_, keyboard_;
    HWND hwnd_ = nullptr;
    int mouse_method_ = 1, keyboard_method_ = 1;
    bool init_screencap() { return init_result; }
    std::shared_ptr<int> make_input(int) { return std::make_shared<int>(1); }
    bool connect();
};
}
#include "win32_connect_extracted.inc"

static bool equals(DPI_AWARENESS_CONTEXT expected) {
    return AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), expected);
}
int main() {
    const auto initial = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    if (!initial || !equals(DPI_AWARENESS_CONTEXT_UNAWARE)) return 77;
    int rc = 0;
    for (int scenario = 0; scenario < 3; ++scenario) {
        if (!SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE)) { rc = 77; break; }
        upstream_probe::Win32ControlUnitMgr manager;
        if (scenario == 0) manager.hwnd_ = reinterpret_cast<HWND>(1); // Invalid handle; checked by the real IsWindow.
        if (scenario == 1) manager.init_result = false; // Isolates initialization failure.
        const bool connected = manager.connect();
        const bool unaware = equals(DPI_AWARENESS_CONTEXT_UNAWARE);
        const bool per_monitor_v2 = equals(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        std::printf("upstream scenario=%d connected=%d unaware=%d pmv2=%d\n", scenario, connected, unaware, per_monitor_v2);
#ifdef MAA_WIN32_COMPATIBLE
        if (connected != (scenario == 2) || !unaware) rc = 1;
#else
        if (connected != (scenario == 2) || !per_monitor_v2) rc = 1;
#endif
    }
    if (!SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE)) rc = 77;
    if (!rc) {
        mws::ScreencapMgr local({mws::CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS), mws::Method_GDI});
        const bool connected = local.connect();
        const auto error = local.last_error();
        std::printf("local invalid window connected=%d unaware=%d error=%u\n", connected, equals(DPI_AWARENESS_CONTEXT_UNAWARE), error.code);
        if (connected || !equals(DPI_AWARENESS_CONTEXT_UNAWARE)) rc = 2;
    }
    SetThreadDpiAwarenessContext(initial);
    return rc;
}
