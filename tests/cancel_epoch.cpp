#include "maa-capture/MaaWSCustomScreencap.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <semaphore>
#include <thread>

namespace {
using namespace std::chrono_literals;
constexpr auto wait_limit = 4s;

struct Interleave {
    std::binary_semaphore entered_a {0}, loaded_a {0}, entered_b {0}, request_finished {0};
    bool saw_a = false, saw_request_load = false, saw_b = false, saw_request_finish = false;
    int captures = 0, releases = 0, stops = 0;
    uint8_t pixels[3] {1, 2, 3};
};
thread_local Interleave* requester_interleave = nullptr;

MaaWSBool capture(void* context, MaaWSFrameInput* frame, MaaWSError*) {
    auto& state = *static_cast<Interleave*>(context);
    switch (++state.captures) {
    case 1: break; // Connect's first frame is consumed before scheduling A and B.
    case 2:
        state.entered_a.release();
        state.saw_request_load = state.loaded_a.try_acquire_for(wait_limit);
        if (!state.saw_request_load) return 0;
        break;
    case 3:
        state.entered_b.release();
        state.saw_request_finish = state.request_finished.try_acquire_for(wait_limit);
        if (!state.saw_request_finish) return 0;
        break;
    default: return 0;
    }
    frame->image = {sizeof(MaaWSImageView), 1, 1, 3, 3, 3, state.pixels};
    frame->info.target_type = MAA_WS_TARGET_CUSTOM;
    frame->info.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(frame->info.source_key, "epoch");
    return 1;
}

void release(void* context) { ++static_cast<Interleave*>(context)->releases; }
void inactive(void* context) { ++static_cast<Interleave*>(context)->stops; }
}

namespace mws {
void cancel_epoch_after_load() {
    if (auto* state = requester_interleave) {
        state->loaded_a.release();
        state->saw_b = state->entered_b.try_acquire_for(wait_limit);
    }
}
}

int main() {
    Interleave state;
    MaaWSCaptureOptions options {sizeof(MaaWSCaptureOptions)};
    options.target.struct_size = sizeof(options.target);
    options.target.type = MAA_WS_TARGET_CUSTOM;
    options.target.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(options.target.source_key, "epoch");
    MaaWSError error {sizeof(MaaWSError)};
    const std::unique_ptr<void, decltype(&MaaWSManagerDestroy)> manager(
        MaaWSManagerCreate(&options, &error), MaaWSManagerDestroy);
    const std::unique_ptr<void, decltype(&MaaWSCancelHandleDestroy)> signal(
        MaaWSManagerGetCancellationHandle(manager.get()), MaaWSCancelHandleDestroy);
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, nullptr, capture, release, inactive};
    MaaWSFrameHandle pending = nullptr;
    const bool ready = signal && MaaWSManagerRegisterCustomUnit(manager.get(), "epoch", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state)
        && MaaWSManagerConnect(manager.get()) && MaaWSManagerScreencap(manager.get(), &pending) && pending;
    MaaWSFrameDestroy(pending);
    if (!ready) {
        MaaWSManagerGetLastError(manager.get(), &error);
        std::fprintf(stderr, "cancel_epoch: provider setup failed: code=%u stage=%u\n", error.code, error.stage);
        return 2;
    }

    bool accepted = false;
    std::thread requester([&] {
        state.saw_a = state.entered_a.try_acquire_for(wait_limit);
        if (state.saw_a) {
            requester_interleave = &state;
            accepted = MaaWSCancelRequest(signal.get());
        }
        state.request_finished.release();
    });
    MaaWSFrameHandle first = nullptr, second = nullptr;
    const bool a = MaaWSManagerScreencap(manager.get(), &first) && first;
    const bool b = a && MaaWSManagerScreencap(manager.get(), &second) && second;
    requester.join();
    const bool read_error = MaaWSManagerGetLastError(manager.get(), &error);
    const bool connected = MaaWSManagerSelectedUnitName(manager.get()) != nullptr;
    const bool interleaved = state.saw_a && state.saw_request_load && state.saw_b && state.saw_request_finish;
    std::printf("cancel_epoch: interleaved=%d A=%d B=%d accepted=%d connected=%d code=%u stage=%u captures=%d releases=%d stops=%d\n",
        interleaved, a, b, accepted, connected, error.code, error.stage, state.captures, state.releases, state.stops);
    MaaWSFrameDestroy(first);
    MaaWSFrameDestroy(second);
    if (!interleaved) return 2;
    return a && b && !accepted && connected && read_error && error.code == MAA_WS_OK
        && state.captures == 3 && state.releases == 3 && state.stops == 0 ? 0 : 1;
}
