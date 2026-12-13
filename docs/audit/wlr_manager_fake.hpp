#pragma once
#include "maa-capture/ScreencapMgr.h"
namespace mws {
inline int audit_wlr_connects = 0, audit_wlr_units = 0, audit_wlr_captures = 0;
inline bool audit_wlr_connect_success = false;
inline bool audit_wlr_roundtrip_failure = false;
struct wl_display {};
inline int wl_display_roundtrip(wl_display*) { return audit_wlr_roundtrip_failure ? -1 : 0; }
struct WaylandClient {
    bool connected_ = false;
    std::unique_ptr<wl_display> display_;
    bool connect(const char*) {
        ++audit_wlr_connects;
        if (audit_wlr_connect_success) { display_ = std::make_unique<wl_display>(); connected_ = true; }
        return connected_;
    }
    bool connected() const { return connected_; }
    bool process_requests() const;
};
#include "wlr_local_wayland_process_extracted.inc"
inline std::weak_ptr<WaylandClient> audit_last_wlr_client;
struct WlrScreencap final : ScreencapBase {
    std::shared_ptr<WaylandClient> client_;
    WlrScreencap(std::shared_ptr<WaylandClient> client, CaptureTarget) : client_(std::move(client)) {
        ++audit_wlr_units; audit_last_wlr_client = client_;
    }
    std::optional<CaptureFrame> screencap() override {
        ++audit_wlr_captures;
        if (!client_->connected() || !client_->process_requests()) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Simulated Wlr capture failure", MAA_WS_METHOD_WLR);
            return {};
        }
        MaaWSFrameInfo source {};
        source.struct_size = sizeof(source);
        source.target_type = MAA_WS_TARGET_WLR;
        source.method = MAA_WS_METHOD_WLR;
        return CaptureFrame {Image(1, 1, 3), source, {}};
    }
};
}
