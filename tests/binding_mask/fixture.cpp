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
struct Frame { uint64_t id; } frames[] = {{101}, {102}, {103}, {104}};
static_assert(std::size(frames) == std::size(reports));
unsigned cursor;
bool connected;
}

uint32_t MaaWSGetAbiVersion() { return MAA_WS_ABI_VERSION; }
uint64_t MaaWSGetApiFeatures() {
    uint64_t features = MAA_WS_FEATURE_FRAMES | MAA_WS_FEATURE_SAMPLE_INFO;
#ifdef REPORT_MASK
    features |= MAA_WS_FEATURE_PROTECTED_CONTENT;
#endif
    return features;
}
MaaWSBool MaaWSGetRuntimeInfo(MaaWSRuntimeInfo* info) {
    *info = {sizeof(*info), MAA_WS_ABI_VERSION, MaaWSGetApiFeatures(), "test", "fixture", "windows", "x64"};
    return 1;
}
uint64_t MaaWSManagerGetAvailableMethods() { return MAA_WS_METHOD_DXGI_DESKTOP_DUP; }
MaaWSManagerHandle MaaWSManagerCreate(const MaaWSCaptureOptions* options, MaaWSError*) {
    if (options->target.type != MAA_WS_TARGET_MONITOR || std::strcmp(options->target.source_key, key) ||
        options->methods != MAA_WS_METHOD_DXGI_DESKTOP_DUP) return nullptr;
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
    std::memcpy(info->source_key, key, sizeof(key));
    info->pixel_width = info->pixel_height = 1;
    return 1;
}
MaaWSBool MaaWSFrameGetSampleInfo(MaaWSFrameHandle handle, MaaWSFrameSampleInfo* sample) {
    auto* frame = static_cast<Frame*>(handle);
    *sample = {sizeof(*sample), MAA_WS_SAMPLE_NEW, frame->id, 1, 2, MASK_SESSION};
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
