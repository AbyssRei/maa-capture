// Exercise the actual manager and shared capture base around the exact
// extracted PipeWire methods, with a synthetic producer and PipeWire API.
#define main backend_alias_probe_main
#include "pipewire_alias.cpp"
#undef main
#include "maa-capture/ScreencapMgr.h"
#include <memory>
#include <thread>
#include <chrono>

namespace mws {
// Windows cannot construct a Linux target through production validation.
// This replaces all validate_options checks, not merely the platform check;
// Manager scheduling and publication stay intact.
bool audit_validation(const CaptureOptions&, MaaWSError&) { return true; }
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
#define validate_options audit_validation
#include "../../source/ScreencapMgr.cpp"
#undef validate_options

class PipeWireAdapter final : public mws::TargetScreencapBase {
public:
    explicit PipeWireAdapter(mws::CaptureTarget target) : TargetScreencapBase(target, MAA_WS_METHOD_PIPEWIRE) {}
    local_probe::PipeWireScreencap backend;
protected:
    std::optional<Image> capture_image() override { return backend.capture_image(); }
};

int run(int mode) {
    const bool fresh_only = mode == 1;
    auto target = mws::CaptureTarget::pipewire(-1, 42);
    mws::CaptureOptions options {target, mws::Method_PipeWire};
    if (fresh_only) options.policy_flags = MAA_WS_POLICY_FRESH_ONLY;
    if (mode == 2) options.max_sample_age_ns = 200'000'000;
    auto adapter = std::make_shared<PipeWireAdapter>(target);
    uint8_t pixels[6]; std::memset(pixels, 0x11, sizeof(pixels));
    spa_chunk chunk{6}; spa_data data{&chunk, pixels}; spa_buffer buffer{&data};
    if (!adapter->backend.copy_raw_frame(&buffer)) return 1;
    mws::ScreencapMgr manager(options);
    mws::ScreencapMgrTestAccess::add(manager, adapter);
    if (!manager.connect()) return 2;
    auto first = manager.screencap();
    if (!first || bool(first->sample.flags & MAA_WS_SAMPLE_CONNECT_PENDING) == fresh_only) return 3;
    if (!fresh_only) {
        first->image.data[0] = 0x55;
        if (adapter->backend.latest_frame_.data[0] != 0x11) return 4;
    }
    std::memset(pixels, 0x22, sizeof(pixels));
    if (!adapter->backend.copy_raw_frame(&buffer)) return 5;
    auto next = manager.screencap();
    if (!next || next->sample.flags != MAA_WS_SAMPLE_NEW || next->image.data[0] != 0x22) return 6;
    const auto prior_sample = next->sample.sample_id;
    next->image.data[0] = 0x77;
    adapter->backend.wait_result = false;
    if (mode == 2) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (mws::capture_clock_ns() - next->sample.sampled_at_ns <= options.max_sample_age_ns) return 8;
    }
    auto replay = manager.screencap();
    if (!replay || replay->image.data[0] != 0x77 || replay->sample.flags != MAA_WS_SAMPLE_NEW || replay->sample.sample_id == prior_sample) return 7;
    std::printf("mode=%d first_is_pending=%d replay_pixel=0x%02x replay_new=1 previous_sample=%llu replay_sample=%llu\n",
        mode, !fresh_only, replay->image.data[0], static_cast<unsigned long long>(prior_sample), static_cast<unsigned long long>(replay->sample.sample_id));
    return 0;
}
int renegotiation(bool fresh_only) {
    auto target = mws::CaptureTarget::pipewire(-1, 42);
    mws::CaptureOptions options {target, mws::Method_PipeWire};
    if (fresh_only) options.policy_flags = MAA_WS_POLICY_FRESH_ONLY;
    auto adapter = std::make_shared<PipeWireAdapter>(target);
    uint8_t pixels[6] = {0x11, 0x22, 0x33, 0x11, 0x22, 0x33};
    spa_chunk chunk {6}; spa_data data {&chunk, pixels}; spa_buffer buffer {&data};
    if (!adapter->backend.copy_raw_frame(&buffer)) return 1;
    mws::ScreencapMgr manager(options);
    mws::ScreencapMgrTestAccess::add(manager, adapter);
    if (!manager.connect()) return 2;
    auto original = manager.screencap();
    if (!original || original->image.data[0] != 0x11 || original->image.data[2] != 0x33) return 3;
    spa_pod rgb {2, 1, fake_rgb};
    local_probe::PipeWireScreencap::pw_on_stream_param_changed(&adapter->backend, SPA_PARAM_Format, &rgb);
    adapter->backend.wait_result = false;
    auto replay = manager.screencap();
    if (!replay || replay->image.data[0] != 0x33 || replay->image.data[1] != 0x22 ||
        replay->image.data[2] != 0x11 || replay->sample.flags != MAA_WS_SAMPLE_NEW) return 4;
    std::printf("renegotiation fresh_only=%d old_bgr=17,34,51 replay_bgr=51,34,17 replay_new=1\n", fresh_only);
    return 0;
}
int invalid_renegotiation(bool fresh_only) {
    auto target = mws::CaptureTarget::pipewire(-1, 42);
    mws::CaptureOptions options {target, mws::Method_PipeWire};
    if (fresh_only) options.policy_flags = MAA_WS_POLICY_FRESH_ONLY;
    auto adapter = std::make_shared<PipeWireAdapter>(target);
    uint8_t old_pixels[6] = {1, 2, 3, 4, 5, 6};
    spa_chunk chunk {6}; spa_data data {&chunk, old_pixels}; spa_buffer buffer {&data};
    if (!adapter->backend.copy_raw_frame(&buffer)) return 1;
    mws::ScreencapMgr manager(options);
    mws::ScreencapMgrTestAccess::add(manager, adapter);
    if (!manager.connect() || !manager.screencap()) return 2;
    spa_pod unsupported {2, 1, fake_unsupported_four_bytes};
    local_probe::PipeWireScreencap::pw_on_stream_param_changed(&adapter->backend, SPA_PARAM_Format, &unsupported);
    uint8_t new_pixels[] = {10, 20, 30, 40, 50, 60, 70, 80};
    chunk.stride = 8; chunk.size = 8; data.data = new_pixels;
    if (!adapter->backend.copy_raw_frame(&buffer)) return 3;
    auto delivered = manager.screencap();
    const uint8_t interpreted[] = {10, 20, 30, 40, 50, 60};
    if (!delivered || delivered->sample.flags != MAA_WS_SAMPLE_NEW ||
        std::memcmp(delivered->image.data, interpreted, 6)) return 4;
    std::printf("invalid renegotiation fresh_only=%d old BGR interpretation=10,20,30,40,50,60 sample_new=1\n", fresh_only);
    return 0;
}
int main() {
    const int normal = run(0);
    if (normal) return normal;
    const int fresh = run(1);
    if (fresh) return fresh + 10;
    const int age = run(2);
    if (age) return age + 20;
    const int format = renegotiation(false);
    if (format) return format + 30;
    const int fresh_format = renegotiation(true);
    if (fresh_format) return fresh_format + 40;
    const int invalid_format = invalid_renegotiation(false);
    if (invalid_format) return invalid_format + 50;
    const int fresh_invalid_format = invalid_renegotiation(true);
    return fresh_invalid_format ? fresh_invalid_format + 60 : 0;
}
