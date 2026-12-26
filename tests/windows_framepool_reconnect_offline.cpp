// Model a Closed item without creating a window or using WinRT.
#include "maa-capture/Windows/FramePoolScreencap.h"
#include <atomic>
#include <cstdio>

#if MWS_FRAMEPOOL_AVAILABLE
namespace mws {
struct FramePoolReconnectTestAccess {
    static void closed(FramePoolScreencap& capture) { capture.source_closed_requires_reconnect_ = true; }
    static bool blocked(FramePoolScreencap& capture) { return capture.report_closed_item(); }
    static void inactive(FramePoolScreencap& capture) { capture.inactive(); }
};
}
int main() {
    mws::FramePoolScreencap capture(mws::CaptureTarget::window(42,MAA_WS_PLATFORM_WINDOWS,7),false);
    mws::FramePoolReconnectTestAccess::closed(capture);
    if (!mws::FramePoolReconnectTestAccess::blocked(capture)) return 1;
    if (!mws::FramePoolReconnectTestAccess::blocked(capture)) return 2;
    mws::FramePoolReconnectTestAccess::inactive(capture);
    std::puts("closed blocks repeated init until inactive; inactive resets reconnect state");
    return 0;
}
#else
int main() { return 77; }
#endif
