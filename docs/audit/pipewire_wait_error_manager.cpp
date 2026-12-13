// Real local manager and publication base combined with extracted PipeWire
// capture/wait methods. PipeWire and the entire creation validation are fakes.
#define main backend_wait_error_main
#include "pipewire_wait_error.cpp"
#undef main
#include "maa-capture/ScreencapMgr.h"
#include <memory>

namespace mws {
bool audit_error_validation(const CaptureOptions&, MaaWSError&) { return true; }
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
#define validate_options audit_error_validation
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
    mws::CaptureOptions options {target, mws::Method_PipeWire};
    options.policy_flags = MAA_WS_POLICY_FRESH_ONLY;
    auto adapter = std::make_shared<Adapter>(target);
    adapter->backend.latest_frame_ = Image(1, 1, 3);
    std::memset(adapter->backend.latest_frame_.data, 0x51, 3);
    mws::ScreencapMgr manager(options);
    mws::ScreencapMgrTestAccess::add(manager, adapter);
    if (!manager.connect()) return 1;
    auto first = manager.screencap();
    auto second = manager.screencap();
    auto fourth = manager.screencap();
    if (!first || !second || fourth || first->image.data[0] != 0x51 || second->image.data[0] != 0x51 ||
        first->sample.flags != MAA_WS_SAMPLE_NEW || second->sample.flags != MAA_WS_SAMPLE_NEW ||
        first->sample.sample_id == second->sample.sample_id || adapter->backend.loop.calls != 4) return 2;
    std::printf("fresh_only: old_pixel=0x%02x first_sample=%llu second_sample=%llu both_marked_new=1 fourth_fails=1 wait_errors=%d\n",
        first->image.data[0], static_cast<unsigned long long>(first->sample.sample_id),
        static_cast<unsigned long long>(second->sample.sample_id), adapter->backend.loop.calls);
    return 0;
}
