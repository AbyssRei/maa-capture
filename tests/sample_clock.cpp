#include "CaptureInternal.hpp"
#include "Windows/NativeSampleClock.hpp"
#include <limits>
#include <cstdio>
#include <cstring>
#include <string>

namespace {
using mws::detail::native_counter_to_ns;
static_assert(native_counter_to_ns(15, 10'000'000) == 1'500);
static_assert(native_counter_to_ns(4, 3) == 1'333'333'333);
static_assert(native_counter_to_ns(0, 10'000'000) == 0 && native_counter_to_ns(-1, 10'000'000) == 0);
static_assert(native_counter_to_ns(1, 0) == 0 && native_counter_to_ns(1, -1) == 0);
static_assert(native_counter_to_ns(std::numeric_limits<int64_t>::max(), 10'000'000) == 0);
constexpr auto source_key = "sample-clock-fixture";
unsigned source_resolutions = 0;
std::string first_sample_trace;
bool tracing = true;
void trace(char event) {
    if (tracing) first_sample_trace += event;
}

struct TimedBackend : mws::TargetScreencapBase {
    uint64_t pulled_at = 0, simulated_native_ns = 0;
    bool timeout = false;
    TimedBackend() : TargetScreencapBase(mws::CaptureTarget::monitor(source_key), 0, true) {}
    std::optional<mws::Image> capture_image() override {
        if (timeout) {
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "Simulated no update");
            return {};
        }
        trace('P');
        pulled_at = mws::capture_clock_ns();
        while (mws::capture_clock_ns() == pulled_at) {}
        if (simulated_native_ns) native_sampled_at_ns_ = simulated_native_ns;
        return mws::Image(2, 3, 3);
    }
};
}

// The test-only hooks run after the actual deep copies, not at readback.
namespace mws {
void test_after_new_clone(CaptureOperation&) { trace('C'); }
void test_after_replay_clone(CaptureOperation&) { trace('R'); }
}

// Link only into this executable. No desktop enumeration, permission, or
// platform capture provider is required to exercise the real publication path.
bool mws::detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError& error) {
    trace('S');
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
    backend.set_operation(std::make_shared<mws::CaptureOperation>());
    const auto frame = backend.screencap();
    tracing = false;
    backend.set_operation({});
    const bool delivered = frame && frame->sample.flags == MAA_WS_SAMPLE_NEW && frame->sample.sampled_at_ns;
    const bool stamped_before_pull = delivered && backend.pulled_at && frame->sample.sampled_at_ns <= backend.pulled_at;
    const bool timestamp_matches = delivered && frame->sample.sampled_at_ns == frame->source.timestamp_ns;
    const bool initially_unknown = frame && frame->sample.native_sampled_at_ns == 0 && frame->sample.native_clock == MAA_WS_NATIVE_CLOCK_UNKNOWN;
    // S: resolve source, P: pull image, C: cache copy complete.
    // Windows also revalidates after the copy, before publishing pixels.
#if defined(_WIN32)
    const bool checked_sources = source_resolutions == 3 && first_sample_trace == "SPSCS";
#else
    const bool checked_sources = source_resolutions == 2 && first_sample_trace == "SPSC";
#endif
    std::printf("first sample: resolutions=%u trace=%s\n", source_resolutions, first_sample_trace.c_str());
    backend.simulated_native_ns = 42;
    const auto sampled = backend.screencap();
    backend.timeout = true;
    const auto replay = backend.screencap();
    backend.timeout = false;
    backend.simulated_native_ns = 0;
    const auto next = backend.screencap();
    const bool independent = sampled && sampled->sample.native_sampled_at_ns == 42
        && sampled->sample.native_clock == MAA_WS_NATIVE_CLOCK_WINDOWS_QPC && sampled->sample.reserved == 0
        && sampled->sample.sampled_at_ns != sampled->sample.native_sampled_at_ns;
    const bool preserved = independent && replay && replay->sample.flags == MAA_WS_SAMPLE_REUSED
        && replay->sample.sample_id == sampled->sample.sample_id && replay->sample.sampled_at_ns == sampled->sample.sampled_at_ns
        && replay->sample.native_sampled_at_ns == sampled->sample.native_sampled_at_ns && replay->sample.native_clock == sampled->sample.native_clock;
    const bool cleared = next && next->sample.native_sampled_at_ns == 0 && next->sample.native_clock == MAA_WS_NATIVE_CLOCK_UNKNOWN;
    std::printf("sample clock: delivered=%d stamped_before_pull=%d timestamp_matches=%d sources=%d unknown=%d independent=%d replay=%d cleared=%d\n",
        delivered, stamped_before_pull, timestamp_matches, checked_sources, initially_unknown, independent, preserved, cleared);
    return stamped_before_pull && timestamp_matches && checked_sources && initially_unknown && independent && preserved && cleared ? 0 : 1;
}
