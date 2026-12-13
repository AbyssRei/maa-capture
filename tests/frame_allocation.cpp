#include "maa-capture/MaaWSCustomScreencap.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <utility>

namespace {
bool fail_allocation = false;

struct Provider {
    int captures = 0, releases = 0, stops = 0;
    uint8_t pixels[3] {1, 2, 3};
};

MaaWSBool capture(void* ptr, MaaWSFrameInput* frame, MaaWSError*) {
    auto& provider = *static_cast<Provider*>(ptr);
    provider.pixels[0] = static_cast<uint8_t>(++provider.captures);
    frame->image = {sizeof(MaaWSImageView), 1, 1, 3, 3, 3, provider.pixels};
    frame->info.target_type = MAA_WS_TARGET_CUSTOM;
    frame->info.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(frame->info.source_key, "allocation");
    return 1;
}
void release(void* ptr) { ++static_cast<Provider*>(ptr)->releases; }
void inactive(void* ptr) { ++static_cast<Provider*>(ptr)->stops; }
}

namespace mws {
void before_c_frame_allocation() {
    if (std::exchange(fail_allocation, false)) throw std::bad_alloc();
}
}

int main() {
    Provider provider;
    MaaWSCaptureOptions options {sizeof(options)};
    options.target.struct_size = sizeof(options.target);
    options.target.type = MAA_WS_TARGET_CUSTOM;
    options.target.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(options.target.source_key, "allocation");
    MaaWSError error {sizeof(error)};
    std::unique_ptr<void, decltype(&MaaWSManagerDestroy)> manager(MaaWSManagerCreate(&options, &error), MaaWSManagerDestroy);
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, nullptr, capture, release, inactive};
    if (!manager || !MaaWSManagerRegisterCustomUnit(manager.get(), "allocation", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &provider)
        || !MaaWSManagerConnect(manager.get()) || provider.captures != 1 || provider.releases != 1) return 2;

    fail_allocation = true;
    MaaWSFrameHandle raw = nullptr;
    const bool first = MaaWSManagerScreencap(manager.get(), &raw);
    const bool exposed_handle = raw != nullptr;
    MaaWSFrameDestroy(raw);
    const bool read_error = MaaWSManagerGetLastError(manager.get(), &error);
    const bool connected = MaaWSManagerSelectedUnitName(manager.get()) != nullptr;
    const bool rejected = !fail_allocation && !first && !exposed_handle && read_error
        && error.code == MAA_WS_INTERNAL_ERROR && error.stage == MAA_WS_STAGE_CAPTURE && connected
        && provider.captures == 1 && provider.releases == 1 && provider.stops == 0;

    raw = nullptr;
    const bool retried = MaaWSManagerScreencap(manager.get(), &raw);
    MaaWSFrameInfo info {sizeof(info)};
    MaaWSFrameSampleInfo sample {sizeof(sample)};
    MaaWSImageView image {sizeof(image)};
    const bool read_frame = retried && raw && MaaWSFrameGetInfo(raw, &info) && MaaWSFrameGetSampleInfo(raw, &sample)
        && MaaWSFrameGetImage(raw, &image);
    const bool pending = (sample.flags & MAA_WS_SAMPLE_CONNECT_PENDING) != 0;
    const unsigned pixel = read_frame ? image.data[0] : 0;
    const bool kept_frame = read_frame && pending && info.frame_id == 1 && pixel == 1
        && provider.captures == 1 && provider.releases == 1 && provider.stops == 0;
    MaaWSFrameDestroy(raw);
    MaaWSManagerInactive(manager.get());
    manager.reset();
    std::printf("frame_allocation: first=%d handle=%d code=%u stage=%u connected=%d retry=%d pending=%d frame_id=%llu pixel=%u captures=%d releases=%d stops=%d\n",
        first, exposed_handle, error.code, error.stage, connected, retried, pending,
        static_cast<unsigned long long>(info.frame_id), pixel, provider.captures, provider.releases, provider.stops);
    return rejected && kept_frame && provider.stops == 1 ? 0 : 1;
}
