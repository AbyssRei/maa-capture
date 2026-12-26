#pragma once
#include "ScreencapBase.h"
#include <map>
#include <memory>
#include <string>
MWS_NS_BEGIN
using ScreencapMethod = uint64_t;
constexpr auto Method_None = MAA_WS_METHOD_NONE;
constexpr auto Method_GDI = MAA_WS_METHOD_GDI;
constexpr auto Method_FramePool = MAA_WS_METHOD_FRAMEPOOL;
constexpr auto Method_DXGI_DesktopDup = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
constexpr auto Method_DXGI_DesktopDup_Window = MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW;
constexpr auto Method_PrintWindow = MAA_WS_METHOD_PRINTWINDOW;
constexpr auto Method_ScreenDC = MAA_WS_METHOD_SCREENDC;
constexpr auto Method_PipeWire = MAA_WS_METHOD_PIPEWIRE;
constexpr auto Method_Wlr = MAA_WS_METHOD_WLR;
constexpr auto Method_ScreenCaptureKit = MAA_WS_METHOD_SCREENCAPTUREKIT;
ScreencapMethod available_builtin_methods();
const char* method_name(ScreencapMethod method);
class ScreencapMgr {
public:
    explicit ScreencapMgr(CaptureOptions options);
    ~ScreencapMgr();
    ScreencapMgr(const ScreencapMgr&) = delete;
    ScreencapMgr& operator=(const ScreencapMgr&) = delete;
    bool register_unit(std::string key, uint32_t scope, uint32_t valid_fields, std::shared_ptr<ScreencapBase> unit);
    bool connect();
    bool connected() const { return connected_; }
    std::optional<CaptureFrame> screencap();
    const std::string& selected_unit_name() const { return selected_unit_name_; }
    const MaaWSError& last_error() const { return error_; }
    bool fail(MaaWSError error) { error_ = error; return false; }
    void inactive();
    std::shared_ptr<CaptureCancellation> cancellation_handle() const { return cancellation_; }
private:
    friend struct ScreencapMgrTestAccess;
    void build_builtin_units();
    bool validate_custom_frame(CaptureFrame& frame, uint32_t stage);
    std::shared_ptr<CaptureOperation> begin_operation(uint32_t stage);
    void end_operation() noexcept;
    struct OperationGuard { ScreencapMgr& manager; ~OperationGuard() { manager.end_operation(); } };
    struct CandidateAttempt;
    bool record_cleanup_failure(const MaaWSError& error, bool has_primary, const char* action) noexcept;
    bool unbind_operation(ScreencapBase& unit, const CaptureOperation& operation, bool has_primary) noexcept;
    bool release_unit(ScreencapBase& unit, uint32_t stage, bool has_primary) noexcept;
    bool stop_selected(uint32_t stage, bool has_primary) noexcept;
    const CaptureOptions options_;
#if MWS_PIPEWIRE_AVAILABLE
    // Bound at creation, independently of selected_ and any native session.
    std::shared_ptr<class PipeWireScreencap> portal_;
    void discard_portal(uint32_t stage, bool has_primary) noexcept;
#endif
    std::map<std::string, std::shared_ptr<ScreencapBase>> units_;
    std::shared_ptr<ScreencapBase> selected_;
    std::optional<CaptureFrame> pending_frame_;
    std::string selected_unit_name_;
    MaaWSError error_ = capture_error(MAA_WS_OK, 0, "");
    uint64_t next_frame_ = 0;
    uint32_t custom_valid_fields_ = 0;
    bool connected_ = false, cleanup_failed_ = false;
    std::shared_ptr<CaptureCancellation> cancellation_ = std::make_shared<CaptureCancellation>();
    uint64_t operation_epoch_ = 0;
};
MWS_NS_END
