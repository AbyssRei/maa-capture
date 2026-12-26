#include "CandidateMethods.hpp"
#include <algorithm>
#include <cstring>
#if defined(_WIN32)
#include "maa-capture/Windows/SafeWindows.hpp"
#include "Windows/NativeSampleClock.hpp"

uint64_t mws::detail::qpc_now_ns() noexcept {
    LARGE_INTEGER ticks {}, frequency {};
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&ticks)) return 0;
    return native_counter_to_ns(ticks.QuadPart, frequency.QuadPart);
}
#endif
namespace mws {
uint32_t current_platform() {
#if defined(_WIN32)
    return MAA_WS_PLATFORM_WINDOWS;
#elif defined(__APPLE__)
    return MAA_WS_PLATFORM_MACOS;
#else
    return MAA_WS_PLATFORM_LINUX;
#endif
}
uint32_t target_scope(const MaaWSCaptureTarget& t) {
    switch (t.type) {
    case MAA_WS_TARGET_MONITOR: case MAA_WS_TARGET_WLR: return MAA_WS_SCOPE_SCREEN;
    case MAA_WS_TARGET_WINDOW: return MAA_WS_SCOPE_WINDOW;
    case MAA_WS_TARGET_PIPEWIRE: case MAA_WS_TARGET_CUSTOM: return t.scope;
    default: return 0;
    }
}
bool method_capabilities(uint64_t method, MaaWSMethodCapabilities& i, MaaWSError& e) {
    if (!method || (method & (method - 1)) || method > Method_ScreenCaptureKit) {
        e = capture_error(MAA_WS_INVALID_ARGUMENT, MAA_WS_STAGE_CREATE, "Expected a single known method bit", method); return false;
    }
    i = {}; i.struct_size = sizeof(i); i.method = method;
    i.platforms = method < Method_PipeWire ? MAA_WS_PLATFORM_WINDOWS : method == Method_ScreenCaptureKit ? MAA_WS_PLATFORM_MACOS : MAA_WS_PLATFORM_LINUX;
    i.scopes = method == Method_DXGI_DesktopDup || method == Method_Wlr ? MAA_WS_SCOPE_SCREEN
        : method == Method_PipeWire ? MAA_WS_SCOPE_SOURCE
        : method == Method_ScreenCaptureKit ? MAA_WS_SCOPE_SCREEN | MAA_WS_SCOPE_WINDOW : MAA_WS_SCOPE_WINDOW;
    i.available = (available_builtin_methods() & method) != 0;
    if (method == Method_ScreenDC || method == Method_DXGI_DesktopDup_Window) i.flags = MAA_WS_LIMIT_VISIBLE_DESKTOP;
    e = capture_error(MAA_WS_OK, 0, ""); return true;
}
bool method_behavior(uint64_t method, MaaWSMethodBehavior& i, MaaWSError& e) {
    MaaWSMethodCapabilities capabilities {};
    if (!method_capabilities(method, capabilities, e)) return false;
    i = {sizeof(i), 0, method, 0};
    if (method < Method_PipeWire) {
        i.flags = method == Method_ScreenDC || method == Method_DXGI_DesktopDup_Window
            ? MAA_WS_BEHAVIOR_MAY_ACTIVATE : MAA_WS_BEHAVIOR_NO_ACTIVATE;
        i.flags |= MAA_WS_BEHAVIOR_UNCANCELLABLE_CALLS;
        if (method == Method_FramePool || method == Method_PrintWindow) i.flags |= MAA_WS_BEHAVIOR_PSEUDO_MINIMIZE;
        if (method == Method_FramePool || method == Method_DXGI_DesktopDup || method == Method_DXGI_DesktopDup_Window)
            i.flags |= MAA_WS_BEHAVIOR_COOPERATIVE_WAIT;
    }
    return true;
}
static bool validate_options_without_pipewire_cache(const CaptureOptions& o, MaaWSError& e) {
    const auto& t = o.target;
    const auto invalid = [&](const char* text) { e = capture_error(MAA_WS_INVALID_ARGUMENT, MAA_WS_STAGE_CREATE, text); return false; };
    if (o.policy.max_native_sample_age_ns && (!detail::native_age_methods || t.type == MAA_WS_TARGET_CUSTOM)) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Native sample age requires a trusted Windows capture method");
        return false;
    }
    if (!o.policy.max_native_sample_age_ns && (o.policy.flags & MAA_WS_POLICY_FRAMEPOOL_CACHE) && (current_platform() != MAA_WS_PLATFORM_WINDOWS || !MWS_FRAMEPOOL_AVAILABLE ||
        t.type != MAA_WS_TARGET_WINDOW || (o.methods && !(o.methods & Method_FramePool)))) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "FramePool caching requires an available authorized FramePool window backend"); return false;
    }
    if ((o.policy.flags & (MAA_WS_POLICY_DXGI_CACHE | MAA_WS_POLICY_STRICT_BACKGROUND)) && current_platform() != MAA_WS_PLATFORM_WINDOWS) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Requested policy requires Windows native backends"); return false;
    }
    if ((o.policy.max_sample_age_ns || (o.policy.flags & MAA_WS_POLICY_FRESH_ONLY)) && t.type == MAA_WS_TARGET_CUSTOM) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Custom providers cannot certify native sampling freshness"); return false;
    }
    if (t.struct_size != sizeof(MaaWSCaptureTarget) || t.reserved ||
        !valid_text(t.source_key) || !valid_text(t.socket_name)) return invalid("Invalid target size, reserved field or UTF-8 string");
    if (!target_scope(t) || (target_scope(t) & (target_scope(t) - 1)) || target_scope(t) > MAA_WS_SCOPE_UNKNOWN) return invalid("Invalid target type or scope");
    if (t.platform && t.platform != current_platform()) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Target platform differs from this runtime"); return false;
    }
    switch (t.type) {
    case MAA_WS_TARGET_MONITOR:
        if (!t.source_key[0] || t.window_id || t.process_id || t.pipewire_fd || t.node_id || t.output_index || t.scope || t.socket_name[0]) return invalid("Monitor requires only a device key");
        if (current_platform() == MAA_WS_PLATFORM_LINUX) { e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Stable monitor targets are unsupported on Linux"); return false; }
        break;
    case MAA_WS_TARGET_WINDOW:
        if (!t.window_id || !t.platform || t.source_key[0] || t.pipewire_fd || t.node_id || t.output_index || t.scope || t.socket_name[0]) return invalid("Window requires platform and native window ID");
        if (current_platform() == MAA_WS_PLATFORM_LINUX || (current_platform() == MAA_WS_PLATFORM_MACOS && t.window_id > UINT32_MAX)) return invalid("Unsupported native window ID");
        break;
    case MAA_WS_TARGET_CUSTOM:
        if (!t.source_key[0] || t.window_id || t.process_id || t.pipewire_fd || t.node_id || t.output_index || t.socket_name[0]) return invalid("Custom requires source key and declared scope");
        if (o.methods) return invalid("Custom targets do not accept builtin method bits");
        if (o.policy.flags & (MAA_WS_POLICY_STRICT_BACKGROUND | MAA_WS_POLICY_DXGI_CACHE)) {
            e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Custom provider behavior cannot satisfy native policies"); return false;
        }
        return true;
    case MAA_WS_TARGET_PIPEWIRE:
        if (t.window_id || t.process_id || t.source_key[0] || t.output_index || t.socket_name[0] || t.pipewire_fd < -1 || !t.node_id || t.node_id == UINT32_MAX) return invalid("Invalid PipeWire target");
        break;
    case MAA_WS_TARGET_WLR:
        if (t.window_id || t.process_id || t.source_key[0] || t.pipewire_fd || t.node_id || t.scope) return invalid("Invalid Wlr target");
        break;
    default: return invalid("Unknown target type");
    }
    if ((t.type == MAA_WS_TARGET_WLR || t.type == MAA_WS_TARGET_PIPEWIRE) && current_platform() != MAA_WS_PLATFORM_LINUX) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "Linux target is unsupported on this platform"); return false;
    }
    const auto methods = detail::candidate_methods(o);
    if (!methods.available || (o.methods & ~methods.available)) {
        e = capture_error(MAA_WS_METHOD_UNAVAILABLE, MAA_WS_STAGE_CREATE, "Requested method is unknown, unbuilt, or outside target scope", o.methods); return false;
    }
    if (o.policy.max_native_sample_age_ns && !(methods.authorized & detail::native_age_methods)) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "No authorized method supports native sample age", o.methods);
        return false;
    }
    if (!methods.enabled) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "No authorized method satisfies strict background policy", o.methods); return false;
    }
    if ((o.policy.flags & MAA_WS_POLICY_FRAMEPOOL_CACHE) && !(methods.enabled & Method_FramePool)) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "FramePool caching requires an available authorized FramePool window backend"); return false;
    }
    if ((o.policy.flags & MAA_WS_POLICY_DXGI_CACHE) && !(methods.enabled & (Method_DXGI_DesktopDup | Method_DXGI_DesktopDup_Window))) {
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "DXGI caching requires an authorized DXGI backend after policy filtering"); return false;
    }
    e = capture_error(MAA_WS_OK, 0, ""); return true;
}

bool validate_options(const CaptureOptions& o, MaaWSError& e) {
    constexpr uint64_t known = MAA_WS_POLICY_FRAMEPOOL_CACHE | MAA_WS_POLICY_DXGI_CACHE |
        MAA_WS_POLICY_STRICT_BACKGROUND | MAA_WS_POLICY_FRESH_ONLY | MAA_WS_POLICY_DIAGNOSTICS | MAA_WS_POLICY_PIPEWIRE_CACHE;
    if (o.policy.flags & ~known) {
        e = capture_error(MAA_WS_INVALID_ARGUMENT, MAA_WS_STAGE_CREATE, "Unknown capture policy flags");
        return false;
    }
    if ((o.policy.flags & MAA_WS_POLICY_PIPEWIRE_CACHE) &&
        (!MWS_PIPEWIRE_AVAILABLE || o.target.type != MAA_WS_TARGET_PIPEWIRE || (o.methods && !(o.methods & Method_PipeWire)))) {
        // On Windows, a strict native-age request reports explicit method unavailability
        // before cache incompatibility. Preserve the existing cache error for all other cases.
        if (detail::native_age_methods && o.policy.max_native_sample_age_ns && o.methods &&
            !validate_options_without_pipewire_cache(o, e) && e.code == MAA_WS_METHOD_UNAVAILABLE) return false;
        e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CREATE, "PipeWire caching requires an available PipeWire source");
        return false;
    }
    return validate_options_without_pipewire_cache(o, e);
}
}
