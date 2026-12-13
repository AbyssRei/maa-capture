// Real Manager source with forced Linux built-in selection on Windows.
// All creation validation and the Wayland/Wlr implementation are substitutes.
#define MWS_WLR_AVAILABLE 1
#define MWS_PIPEWIRE_AVAILABLE 0
#include "maa-capture/ScreencapMgr.h"
#include <cstdio>
#include <cstring>
namespace mws { bool audit_validation(const CaptureOptions&, MaaWSError&) { return true; } }
#define validate_options audit_validation
#include "wlr_local_manager_extracted.inc"
#undef validate_options

bool initial_failure() {
    auto target = mws::CaptureTarget::wlr("mock-wayland", 0);
    mws::ScreencapMgr manager({target, mws::Method_Wlr});
    mws::audit_wlr_connect_success = false;
    bool first = manager.connect();
    auto first_error = manager.last_error();
    int first_connects = mws::audit_wlr_connects, first_units = mws::audit_wlr_units;
    mws::audit_wlr_connect_success = true;
    bool second = manager.connect(), connected = manager.connected();
    auto frame = manager.screencap();
    std::printf("local manager model: first=%d first_error=%u first_message='%s' first_connects=%d first_units=%d retry=%d connected=%d capture=%d connects=%d units=%d captures=%d\n",
        first, first_error.code, first_error.message, first_connects, first_units, second, connected, bool(frame),
        mws::audit_wlr_connects, mws::audit_wlr_units, mws::audit_wlr_captures);
    return !first && first_error.code == MAA_WS_METHOD_UNAVAILABLE && std::strcmp(first_error.message, "No matching capture provider") == 0 &&
        first_connects == 1 && first_units == 0 &&
        second && connected && frame && mws::audit_wlr_connects == 2 && mws::audit_wlr_units == 1 &&
        mws::audit_wlr_captures == 1;
}

bool established_failure() {
    mws::audit_wlr_connects = mws::audit_wlr_units = mws::audit_wlr_captures = 0;
    mws::audit_wlr_connect_success = true; mws::audit_wlr_roundtrip_failure = false;
    auto target = mws::CaptureTarget::wlr("mock-wayland", 0);
    mws::ScreencapMgr manager({target, mws::Method_Wlr});
    if (!manager.connect() || !manager.screencap()) return false;
    auto client = mws::audit_last_wlr_client.lock();
    if (!client || !client->connected()) return false;
    mws::audit_wlr_roundtrip_failure = true;
    bool capture = bool(manager.screencap()), manager_connected = manager.connected(), client_connected = client->connected();
    bool reconnect = manager.connect(), connected_after_retry = manager.connected();
    const int retry_calls = mws::audit_wlr_connects, retry_units = mws::audit_wlr_units;
    mws::audit_wlr_roundtrip_failure = false;
    mws::ScreencapMgr fresh({target, mws::Method_Wlr});
    bool fresh_connected = fresh.connect(), fresh_frame = bool(fresh.screencap());
    std::printf("established model: failed_capture=%d manager_connected=%d client_connected=%d reconnect=%d connected_after_retry=%d retry_connects=%d retry_units=%d fresh_connected=%d fresh_capture=%d total_connects=%d\n",
        !capture, manager_connected, client_connected, reconnect, connected_after_retry, retry_calls, retry_units,
        fresh_connected, fresh_frame, mws::audit_wlr_connects);
    return !capture && manager_connected && client_connected && !reconnect && !connected_after_retry && retry_calls == 1 &&
        retry_units == 1 && fresh_connected && fresh_frame && mws::audit_wlr_connects == 2;
}
int main() {
    return initial_failure() && established_failure() ? 0 : 1;
}
