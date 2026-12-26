// A single synthetic monitor, no OS capture. The disabled DLL deliberately
// supplies nonzero fields without advertising them to exercise ABI fallback.
#include <cstdint>
#include <cstring>
#include <iterator>
#include "maa-capture/MaaWSCustomScreencap.h"

namespace {
constexpr uint32_t reports[] = {1, 2, 0, 99};
constexpr uint8_t pixels[] = {9, 27, 81};
constexpr char key[] = "mask-fixture";
constexpr char age_key[] = "age-fixture";
struct Frame { uint64_t id; } frames[] = {{101}, {102}, {103}, {104}};
static_assert(std::size(frames) == std::size(reports));
unsigned cursor;
bool connected;
bool echo_policy;
MaaWSCapturePolicy policy;

MaaWSManagerHandle reject(MaaWSError* error, uint32_t code, const char* message) {
    if (error) {
        *error = {sizeof(*error), code, MAA_WS_STAGE_CREATE};
        std::memcpy(error->message, message, std::strlen(message) + 1);
    }
    return nullptr;
}
}

uint32_t MaaWSGetAbiVersion() { return MAA_WS_ABI_VERSION; }
uint64_t MaaWSGetApiFeatures() {
    uint64_t features = MAA_WS_FEATURE_FRAMES | MAA_WS_FEATURE_SAMPLE_INFO;
#ifdef REPORT_MASK
    features |= MAA_WS_FEATURE_PROTECTED_CONTENT;
#endif
#ifdef REPORT_AGE
    features |= MAA_WS_FEATURE_NATIVE_SAMPLE_AGE | MAA_WS_FEATURE_DXGI_CACHE | MAA_WS_FEATURE_FRAME_FRESHNESS;
#endif
    return features;
}
MaaWSBool MaaWSGetRuntimeInfo(MaaWSRuntimeInfo* info) {
    *info = {sizeof(*info), MAA_WS_ABI_VERSION, MaaWSGetApiFeatures(), "test", "fixture", "windows", "x64"};
    return 1;
}
uint64_t MaaWSManagerGetAvailableMethods() { return MAA_WS_METHOD_DXGI_DESKTOP_DUP; }
MaaWSManagerHandle MaaWSManagerCreate(const MaaWSCaptureOptions* options, MaaWSError* error) {
    if (!std::strcmp(options->target.source_key, age_key)) {
        if (options->target.type == MAA_WS_TARGET_CUSTOM && !options->methods &&
            options->policy.max_native_sample_age_ns) {
            return reject(error, MAA_WS_UNSUPPORTED_OPTION, "fixture rejects native age on custom targets");
        }
        if (options->struct_size != sizeof(*options) || options->target.struct_size != sizeof(options->target) ||
            options->target.type != MAA_WS_TARGET_MONITOR || options->methods != MAA_WS_METHOD_DXGI_DESKTOP_DUP) {
            return reject(error, MAA_WS_INVALID_ARGUMENT, "fixture received invalid age options");
        }
        if (options->policy.flags & ~63ULL) {
            return reject(error, MAA_WS_INVALID_ARGUMENT, "fixture rejects unknown policy flags");
        }
        // Accept and echo even nonzero native age when 16384 is absent. If a
        // binding skips its feature gate, it cannot pass via native rejection.
        policy = options->policy;
        echo_policy = true;
        return &cursor;
    }
    if (options->target.type != MAA_WS_TARGET_MONITOR || std::strcmp(options->target.source_key, key) ||
        options->methods != MAA_WS_METHOD_DXGI_DESKTOP_DUP) return nullptr;
    echo_policy = false;
    return &cursor;
}
MaaWSBool MaaWSManagerConnect(MaaWSManagerHandle) {
    cursor = 0;
    connected = true;
    return 1;
}
MaaWSBool MaaWSManagerScreencap(MaaWSManagerHandle, MaaWSFrameHandle* out) {
    if (!connected || cursor >= std::size(frames)) return 0;
    *out = &frames[cursor++];
    return 1;
}
MaaWSBool MaaWSFrameGetImage(MaaWSFrameHandle, MaaWSImageView* view) {
    *view = {sizeof(*view), 1, 1, 3, 3, 3, pixels};
    return 1;
}
MaaWSBool MaaWSFrameGetInfo(MaaWSFrameHandle handle, MaaWSFrameInfo* info) {
    *info = {sizeof(*info), MAA_WS_TARGET_MONITOR, static_cast<Frame*>(handle)->id, 1,
             MAA_WS_METHOD_DXGI_DESKTOP_DUP, MAA_WS_SCOPE_SCREEN};
    if (echo_policy) std::memcpy(info->source_key, age_key, sizeof(age_key));
    else std::memcpy(info->source_key, key, sizeof(key));
    info->pixel_width = info->pixel_height = 1;
    return 1;
}
MaaWSBool MaaWSFrameGetSampleInfo(MaaWSFrameHandle handle, MaaWSFrameSampleInfo* sample) {
    auto* frame = static_cast<Frame*>(handle);
    *sample = {sizeof(*sample), MAA_WS_SAMPLE_NEW, frame->id, 1, 2, MASK_SESSION};
    if (echo_policy) {
        // Test-only wire echo, not timestamps or an implementation of freshness.
        sample->sampled_at_ns = policy.max_sample_age_ns;
        sample->native_sampled_at_ns = policy.max_native_sample_age_ns;
        sample->delivered_at_ns = policy.flags;
        return 1;
    }
#ifndef ZERO_REPORTS
    sample->protected_content_status = reports[frame - frames];
#endif
    return 1;
}
void MaaWSFrameDestroy(MaaWSFrameHandle) {}
void MaaWSManagerInactive(MaaWSManagerHandle) { connected = false; }
void MaaWSManagerDestroy(MaaWSManagerHandle) { connected = false; }

// Mandatory symbols resolved at load time but unused in this scenario.
MaaWSBool MaaWSManagerGetLastError(MaaWSManagerHandle, MaaWSError*) { return 0; }
const char* MaaWSManagerSelectedUnitName(MaaWSManagerHandle) { return "fixture"; }
MaaWSBool MaaWSManagerRegisterCustomUnit(MaaWSManagerHandle, const char*, uint32_t, uint32_t,
                                       const MaaWSCustomScreencapCallbacks*, void*) { return 0; }
MaaWSBool MaaWSGetMethodCapabilities(uint64_t, MaaWSMethodCapabilities*, MaaWSError*) { return 0; }
MaaWSMonitorSnapshotHandle MaaWSMonitorSnapshotCreate(MaaWSError*) { return nullptr; }
void MaaWSMonitorSnapshotDestroy(MaaWSMonitorSnapshotHandle) {}
MaaWSBool MaaWSMonitorSnapshotGetCount(MaaWSMonitorSnapshotHandle, uint32_t*, uint64_t*) { return 0; }
MaaWSBool MaaWSMonitorSnapshotGetInfo(MaaWSMonitorSnapshotHandle, uint32_t, MaaWSMonitorInfo*) { return 0; }
