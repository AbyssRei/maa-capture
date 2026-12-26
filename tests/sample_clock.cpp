#include "CaptureInternal.hpp"
#include <cstdio>
#include <cstring>

namespace {
constexpr auto source_key = "sample-clock-fixture";
unsigned source_resolutions = 0;

struct TimedBackend : mws::TargetScreencapBase {
    uint64_t pulled_at = 0;
    TimedBackend() : TargetScreencapBase(mws::CaptureTarget::monitor(source_key), 0) {}
    std::optional<mws::Image> capture_image() override {
        pulled_at = mws::capture_clock_ns();
        while (mws::capture_clock_ns() == pulled_at) {}
        return mws::Image(2, 3, 3);
    }
};
}

// Link only into this executable. No desktop enumeration, permission, or
// platform capture provider is required to exercise the real publication path.
bool mws::detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError& error) {
    ++source_resolutions;
    if (target.type != MAA_WS_TARGET_MONITOR || std::strcmp(target.source_key, source_key) != 0) {
        error = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "Unexpected sample-clock fixture target");
        return false;
    }
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = target.type;
    info.scope = MAA_WS_SCOPE_SCREEN;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.pixel_width = 3;
    info.pixel_height = 2;
    copy_text(info.source_key, source_key);
    return true;
}

int main() {
    TimedBackend backend;
    const auto frame = backend.screencap();
    const bool delivered = frame && frame->sample.flags == MAA_WS_SAMPLE_NEW && frame->sample.sampled_at_ns;
    const bool stamped_before_pull = delivered && backend.pulled_at && frame->sample.sampled_at_ns <= backend.pulled_at;
    const bool timestamp_matches = delivered && frame->sample.sampled_at_ns == frame->source.timestamp_ns;
    std::printf("sample clock: delivered=%d stamped_before_pull=%d timestamp_matches=%d resolve_calls=%u native_error=%u\n",
        delivered, stamped_before_pull, timestamp_matches, source_resolutions, unsigned(backend.last_error().code));
    return stamped_before_pull && timestamp_matches && source_resolutions == 2 ? 0 : 1;
}
