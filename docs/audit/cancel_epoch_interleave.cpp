// CDB freezes the requester after its initial epoch load until B enters capture.
// The probe uses only the public C API and does not modify the library's state.
#include "maa-capture/MaaWSCustomScreencap.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

// CDB opens this test-only gate after freezing the requester. It never writes
// to the Manager or its cancellation state. This fixture targets MSVC x64 Debug.
extern "C" { std::atomic_bool cancel_epoch_allow_a_return {false}; }
static_assert(sizeof(cancel_epoch_allow_a_return) == 1);
extern "C" void cancel_epoch_enter_b() { std::puts("B entered capture callback"); }

struct Provider {
    std::atomic_bool entered_a {false}, request_finished {false};
    int captures = 0, releases = 0, stops = 0;
    uint8_t pixels[3] {1, 2, 3};
};

static bool wait_for(const std::atomic_bool& flag) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!flag.load() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return flag.load();
}

static MaaWSBool capture(void* ctx, MaaWSFrameInput* frame, MaaWSError*) {
    auto& provider = *static_cast<Provider*>(ctx);
    switch (++provider.captures) {
    case 1: break; // Connect's initial sample. Consume it before scheduling A and B.
    case 2:
        provider.entered_a.store(true);
        if (!wait_for(cancel_epoch_allow_a_return)) return 0;
        break;
    case 3:
        cancel_epoch_enter_b();
        if (!wait_for(provider.request_finished)) return 0;
        break;
    default: return 0;
    }
    frame->image = {sizeof(MaaWSImageView), 1, 1, 3, 3, 3, provider.pixels};
    frame->info.target_type = MAA_WS_TARGET_CUSTOM;
    frame->info.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(frame->info.source_key, "epoch");
    return 1;
}

static void release(void* ctx) { ++static_cast<Provider*>(ctx)->releases; }
static void inactive(void* ctx) { ++static_cast<Provider*>(ctx)->stops; }

int main() {
    Provider provider;
    MaaWSCaptureOptions options {}; options.struct_size = sizeof(options); options.target.struct_size = sizeof(options.target);
    options.target.type = MAA_WS_TARGET_CUSTOM; options.target.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(options.target.source_key, "epoch");
    MaaWSError error {}; error.struct_size = sizeof(error);
    const auto manager = MaaWSManagerCreate(&options, &error);
    if (!manager) return 2;
    const auto signal = MaaWSManagerGetCancellationHandle(manager);
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, nullptr, capture, release, inactive};
    if (!signal || !MaaWSManagerRegisterCustomUnit(manager, "epoch", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &provider)) {
        MaaWSCancelHandleDestroy(signal);
        MaaWSManagerDestroy(manager);
        return 2;
    }
    MaaWSFrameHandle pending = nullptr;
    const bool ready = MaaWSManagerConnect(manager) && MaaWSManagerScreencap(manager, &pending) && pending;
    MaaWSFrameDestroy(pending);
    if (!ready) {
        MaaWSManagerDestroy(manager);
        MaaWSCancelHandleDestroy(signal);
        return 2;
    }
    bool request_accepted = false;
    std::thread requester([&] {
        if (wait_for(provider.entered_a)) request_accepted = MaaWSCancelRequest(signal);
        provider.request_finished.store(true);
    });
    MaaWSFrameHandle first = nullptr, second = nullptr;
    const bool a = MaaWSManagerScreencap(manager, &first);
    const bool b = a && MaaWSManagerScreencap(manager, &second);
    MaaWSManagerGetLastError(manager, &error);
    requester.join();
    std::printf("epoch probe: A=%d B=%d accepted=%d code=%u stage=%u captures=%d releases=%d stops=%d\n",
                a, b, request_accepted, error.code, error.stage, provider.captures, provider.releases, provider.stops);
    const bool ok = a && first && b && second && !request_accepted && error.code == MAA_WS_OK
        && provider.captures == 3 && provider.releases == 3 && provider.stops == 0;
    MaaWSFrameDestroy(first);
    MaaWSFrameDestroy(second);
    MaaWSManagerDestroy(manager);
    MaaWSCancelHandleDestroy(signal);
    return ok ? 0 : 1;
}
