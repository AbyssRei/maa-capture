// Actual local manager/publication with extracted backend callbacks; PipeWire,
// buffer copying and all creation validation are synthetic.
#define main backend_disconnect_main
#include "pipewire_disconnect_wait.cpp"
#undef main
#include "maa-capture/ScreencapMgr.h"
#include <memory>

namespace mws {
bool audit_disconnect_validation(const CaptureOptions&, MaaWSError&) { return true; }
struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& manager, std::shared_ptr<ScreencapBase> unit) {
        manager.units_.emplace("PipeWire", std::move(unit));
    }
};
}
#undef LogDebug
#undef LogInfo
#undef LogWarn
#undef LogError
#undef LogFunc
#undef VAR
#undef VAR_VOIDP
#define validate_options audit_disconnect_validation
#include "../../source/ScreencapMgr.cpp"
#undef validate_options

class Adapter final : public mws::TargetScreencapBase {
public:
    explicit Adapter(mws::CaptureTarget target) : TargetScreencapBase(target, MAA_WS_METHOD_PIPEWIRE) {}
    local_probe::PipeWireScreencap backend;
protected:
    std::optional<Image> capture_image() override { return backend.capture_image(); }
};
int main() {
    auto target = mws::CaptureTarget::pipewire(-1, 42);
    auto adapter = std::make_shared<Adapter>(target);
    seed(adapter->backend);
    adapter->backend.loop.event = [&] {
        auto& backend = adapter->backend;
        local_probe::PipeWireScreencap::pw_on_stream_state_changed(&backend, PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, "test");
        local_probe::PipeWireScreencap::pw_on_stream_process(&backend);
    };
    mws::ScreencapMgr manager({target, mws::Method_PipeWire});
    mws::ScreencapMgrTestAccess::add(manager, adapter);
    if (!manager.connect() || adapter->backend.connected_) return 1;
    auto frame = manager.screencap();
    if (!frame || frame->image.data[0] != 0x77 || !(frame->sample.flags & MAA_WS_SAMPLE_NEW) ||
        !(frame->sample.flags & MAA_WS_SAMPLE_CONNECT_PENDING)) return 2;
    const auto later = manager.screencap();
    std::printf("connect_success=1 backend_connected=%d delivered_pixel=0x%02x flags=%u later_frame=%d manager_connected=%d\n",
        adapter->backend.connected_, frame->image.data[0], frame->sample.flags, later.has_value(), manager.connected());
    return later ? 3 : 0;
}
