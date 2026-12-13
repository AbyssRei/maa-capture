// Real Manager, PrintWindow wrapper and helper; window API and the wrapper's
// inner source/frames are synthetic. No actual window is modified.
#define MWS_MANAGER_HELPER_FIXTURE
#include "local_pseudo_recovery.cpp"
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h"
#include <cstring>

static int inner_samples = 0;
namespace mws {
bool TargetScreencapBase::validate_source() { return true; }
bool TargetScreencapBase::validate_pending_frame(const CaptureFrame&) { return true; }
std::optional<CaptureFrame> TargetScreencapBase::screencap() {
    ++inner_samples;
    MaaWSFrameInfo source{}; source.struct_size = sizeof(source); source.target_type = MAA_WS_TARGET_CUSTOM;
    source.scope = MAA_WS_SCOPE_UNKNOWN; std::strcpy(source.source_key, "test");
    return CaptureFrame{Image(1, 1, 3), source, {}};
}
std::optional<Image> PrintWindowScreencap::capture_image() { return {}; }
}

int main() {
    permit_alpha = true;
    const auto target = mws::CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS, 42);
    auto wrapper = std::make_shared<mws::PrintWindowWithPseudoMinimizeScreencap>(target);
    mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
    if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, wrapper) || !manager.connect()) return 1;
    if (style_writes != 1 || alpha_writes != 1 || iconic || inner_samples != 1) return 2;
    const bool direct_reconnect = manager.connect();
    const auto reconnect_error = manager.last_error().code;
    std::cout << "reconnect=" << direct_reconnect << " cleanup_error=" << reconnect_error
              << " style_writes=" << style_writes << " alpha_writes=" << alpha_writes
              << " samples=" << inner_samples << " iconic=" << iconic << "\n";
    if (!direct_reconnect || reconnect_error != MAA_WS_PERMISSION_DENIED || style_writes != 2 || alpha_writes != 1 || inner_samples != 2 || iconic) return 3;
    manager.inactive();
    const int writes_after_failure = style_writes;
    permit_rollback = true;
    manager.inactive();
    std::cout << "failed_stop_style_writes=" << writes_after_failure << " after_second_inactive=" << style_writes
              << " modified=" << bool(style & WS_EX_LAYERED) << "\n";
    if (style_writes != writes_after_failure || !(style & WS_EX_LAYERED)) return 4;
    if (!manager.connect() || inner_samples != 3) return 5;
    manager.inactive();
    if (style != 8 || property || !iconic) return 6;
    std::cout << "later activation and successful stop restored simulated window state\n";
}
