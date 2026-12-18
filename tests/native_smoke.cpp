#include "maa-capture/MaaWSCustomScreencap.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
struct State {
    enum class CancelAt { None, Connect, Capture };
    int connects = 0, captures = 0, released = 0, inactive = 0;
    bool wrong = false, short_data = false, request_accepted = false;
    CancelAt cancel_at = CancelAt::None;
    uint32_t reported_error = MAA_WS_OK;
    void (*edit_error)(MaaWSError&) = nullptr;
    MaaWSCancelHandle cancellation = nullptr;
    std::array<uint8_t,12> pixels {10,20,30,255,40,50,60,255,0,0,0,0};
};
static MaaWSBool connect_callback(void* ptr) {
    auto& s = *static_cast<State*>(ptr);
    ++s.connects;
    if (s.cancel_at == State::CancelAt::Connect) s.request_accepted = MaaWSCancelRequest(s.cancellation);
    return 1;
}
static MaaWSBool capture(void* ptr, MaaWSFrameInput* out, MaaWSError* error) {
    auto& s = *static_cast<State*>(ptr);
    ++s.captures;
    if (s.cancel_at == State::CancelAt::Capture) s.request_accepted = MaaWSCancelRequest(s.cancellation);
    if (s.reported_error) {
        error->code = s.reported_error;
        error->stage = MAA_WS_STAGE_CALLBACK;
        error->native_code = 42;
        std::strcpy(error->native_domain, "test-provider");
        std::strcpy(error->message, "Provider aborted this frame");
    }
    if (s.edit_error) s.edit_error(*error);
    if (s.reported_error) return 0;
    out->image = {sizeof(MaaWSImageView),2,1,4,12,s.short_data ? 7ULL : 12ULL,s.pixels.data()};
    out->info.target_type = MAA_WS_TARGET_CUSTOM; out->info.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(out->info.source_key, s.wrong ? "wrong" : "test"); return 1;
}
static void release(void* ptr) { ++static_cast<State*>(ptr)->released; }
static void inactive(void* ptr) { ++static_cast<State*>(ptr)->inactive; }

static bool cancelled_connect(const MaaWSCaptureOptions& options, State::CancelAt cancel_at) {
    State state;
    state.cancel_at = cancel_at;
    MaaWSError error {}; error.struct_size = sizeof(error);
    const auto manager = MaaWSManagerCreate(&options, &error);
    if (!manager) return false;
    state.cancellation = MaaWSManagerGetCancellationHandle(manager);
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, connect_callback, capture, release, inactive};
    const bool registered = state.cancellation && MaaWSManagerRegisterCustomUnit(manager, "test", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state);
    const bool connected = registered && MaaWSManagerConnect(manager);
    const int expected_captures = cancel_at == State::CancelAt::Capture ? 1 : 0;
    bool ok = registered && !connected && MaaWSManagerGetLastError(manager, &error)
        && error.code == MAA_WS_CANCELLED && error.stage == MAA_WS_STAGE_CONNECT
        && state.request_accepted && state.connects == 1 && state.captures == expected_captures
        && state.released == expected_captures && state.inactive == 1 && !MaaWSManagerSelectedUnitName(manager)
        && !MaaWSCancelRequest(state.cancellation);
    if (!ok) {
        std::fprintf(stderr, "cancel during %s: accepted=%d connected=%d code=%u stage=%u callbacks(connect/capture/release/inactive)=%d/%d/%d/%d; expected capture/release=%d/%d\n",
                     cancel_at == State::CancelAt::Connect ? "connect" : "capture", state.request_accepted, connected,
                     error.code, error.stage, state.connects, state.captures, state.released, state.inactive,
                     expected_captures, expected_captures);
    }
    MaaWSFrameHandle frame = nullptr;
    ok = ok && !MaaWSManagerScreencap(manager, &frame) && !frame;
    MaaWSFrameDestroy(frame);
    frame = nullptr;
    state.cancel_at = State::CancelAt::None;
    ok = ok && MaaWSManagerConnect(manager) && MaaWSManagerScreencap(manager, &frame) && frame
        && state.connects == 2 && state.captures == expected_captures + 1 && state.released == expected_captures + 1;
    MaaWSFrameDestroy(frame);
    MaaWSManagerDestroy(manager);
    ok = ok && state.inactive == 2 && !MaaWSCancelRequest(state.cancellation);
    MaaWSCancelHandleDestroy(state.cancellation);
    return ok;
}

static bool provider_interrupt(const MaaWSCaptureOptions& options, uint32_t provider_code, bool request_cancel) {
    State state;
    MaaWSError error {}; error.struct_size = sizeof(error);
    const auto manager = MaaWSManagerCreate(&options, &error);
    if (!manager) return false;
    state.cancellation = MaaWSManagerGetCancellationHandle(manager);
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, connect_callback, capture, release, inactive};
    MaaWSFrameHandle frame = nullptr;
    bool ok = state.cancellation && MaaWSManagerRegisterCustomUnit(manager, "test", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state)
        && MaaWSManagerConnect(manager) && MaaWSManagerScreencap(manager, &frame) && frame;
    MaaWSFrameDestroy(frame);
    frame = nullptr;

    state.reported_error = provider_code;
    if (request_cancel) state.cancel_at = State::CancelAt::Capture;
    ok = ok && !MaaWSManagerScreencap(manager, &frame) && !frame && MaaWSManagerGetLastError(manager, &error);
    MaaWSFrameDestroy(frame);
    frame = nullptr;
    const bool connected = MaaWSManagerSelectedUnitName(manager) != nullptr;
    ok = ok && state.request_accepted == request_cancel && connected == !request_cancel
        && state.inactive == int(request_cancel) && state.connects == 1 && state.captures == 2 && state.released == 2;
    if (request_cancel) {
        ok = ok && error.code == MAA_WS_CANCELLED && error.stage == MAA_WS_STAGE_CAPTURE && error.native_code == 0;
    } else {
        ok = ok && error.code == provider_code && error.stage == MAA_WS_STAGE_CALLBACK && error.native_code == 42
            && !std::strcmp(error.native_domain, "test-provider") && !std::strcmp(error.message, "Provider aborted this frame");
        state.reported_error = MAA_WS_OK;
        ok = ok && MaaWSManagerScreencap(manager, &frame) && frame
            && state.connects == 1 && state.captures == 3 && state.released == 3;
        MaaWSFrameDestroy(frame);
    }
    if (!ok) {
        std::fprintf(stderr, "provider report=%u request=%d: accepted=%d connected=%d code=%u stage=%u callbacks(connect/capture/release/inactive)=%d/%d/%d/%d\n",
                     provider_code, request_cancel, state.request_accepted, connected, error.code, error.stage,
                     state.connects, state.captures, state.released, state.inactive);
    }
    MaaWSManagerDestroy(manager);
    ok = ok && state.inactive == 1 && !MaaWSCancelRequest(state.cancellation);
    MaaWSCancelHandleDestroy(state.cancellation);
    return ok;
}

static bool provider_error_fields(const MaaWSCaptureOptions& options) {
    struct Case { const char* name; void (*edit)(MaaWSError&); bool valid; };
    const Case cases[] {
        {"unknown stage", [](auto& e) { e.stage = 999; }, false},
        {"nonzero reserved", [](auto& e) { e.reserved = 7; }, false},
        {"unknown method", [](auto& e) { e.method = 1ULL << 63; }, false},
        {"built-in method", [](auto& e) { e.method = MAA_WS_METHOD_GDI; }, false},
        {"unrelated stage", [](auto& e) { e.stage = MAA_WS_STAGE_ENUMERATE; }, false},
        {"small struct", [](auto& e) { --e.struct_size; }, false},
        {"large struct", [](auto& e) { ++e.struct_size; }, false},
        {"missing error code", [](auto& e) { e.code = MAA_WS_OK; }, false},
        {"unknown error code", [](auto& e) { e.code = MAA_WS_STALE_FRAME + 1; }, false},
        {"unterminated domain", [](auto& e) { std::memset(e.native_domain, 'a', sizeof(e.native_domain)); }, false},
        {"invalid UTF-8 message", [](auto& e) { e.message[0] = static_cast<char>(0xff); e.message[1] = 0; }, false},
        {"omitted stage", [](auto& e) { e.stage = 0; }, true},
        {"capture stage", [](auto& e) { e.stage = MAA_WS_STAGE_CAPTURE; }, true},
        {"callback stage", nullptr, true},
    };
    State state;
    MaaWSError error {}; error.struct_size = sizeof(error);
    const auto manager = MaaWSManagerCreate(&options, &error);
    if (!manager) return false;
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, connect_callback, capture, release, inactive};
    MaaWSFrameHandle frame = nullptr;
    bool ok = MaaWSManagerRegisterCustomUnit(manager, "test", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state)
        && MaaWSManagerConnect(manager) && MaaWSManagerScreencap(manager, &frame) && frame;
    MaaWSFrameDestroy(frame);
    frame = nullptr;
    state.reported_error = MAA_WS_TIMEOUT;
    for (const auto& test : cases) {
        if (!ok) break;
        const int releases = state.released;
        state.edit_error = test.edit;
        const bool captured = MaaWSManagerScreencap(manager, &frame);
        const bool read = MaaWSManagerGetLastError(manager, &error);
        ok = !captured && !frame && read && state.released == releases + 1 && !state.inactive
            && MaaWSManagerSelectedUnitName(manager) && error.struct_size == sizeof(error)
            && !error.reserved && !error.method && error.stage == MAA_WS_STAGE_CALLBACK;
        if (test.valid) {
            ok = ok && error.code == MAA_WS_TIMEOUT && error.native_code == 42
                && !std::strcmp(error.native_domain, "test-provider") && !std::strcmp(error.message, "Provider aborted this frame");
        } else {
            ok = ok && error.code == MAA_WS_CAPTURE_FAILED && !error.native_code && !error.native_domain[0] && error.message[0];
        }
        if (!ok) {
            std::fprintf(stderr, "callback error %s: captured=%d code=%u stage=%u reserved=%u method=%llu\n",
                         test.name, captured, error.code, error.stage, error.reserved, static_cast<unsigned long long>(error.method));
        }
        MaaWSFrameDestroy(frame);
        frame = nullptr;
    }
    const auto last_failure = error;
    state.reported_error = MAA_WS_OK;
    state.edit_error = [](auto& e) { e.code = MAA_WS_CANCELLED; e.stage = 999; e.reserved = 7; };
    ok = ok && MaaWSManagerScreencap(manager, &frame) && frame && state.connects == 1 && state.released == state.captures
        && MaaWSManagerGetLastError(manager, &error) && std::memcmp(&error, &last_failure, sizeof(error)) == 0;
    MaaWSFrameDestroy(frame);
    MaaWSManagerDestroy(manager);
    return ok && state.inactive == 1;
}

static constexpr auto operation_budget = std::chrono::milliseconds(100);
static constexpr auto past_budget = operation_budget + std::chrono::milliseconds(20);

static MaaWSBool late_frame(void* ptr, MaaWSFrameInput* frame, MaaWSError* error) {
    std::this_thread::sleep_until(std::chrono::steady_clock::now() + past_budget);
    return capture(ptr, frame, error); // Valid frame, not a provider-reported timeout.
}

static bool deadline_isolation(MaaWSCaptureOptions options, bool timeout_a) {
    State state;
    auto& policy = options.policy;
    policy.connect_timeout_ns = policy.first_frame_timeout_ns = policy.capture_timeout_ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(operation_budget).count();
    MaaWSError error {sizeof(error)};
    const std::unique_ptr<void, decltype(&MaaWSManagerDestroy)> manager(
        MaaWSManagerCreate(&options, &error), MaaWSManagerDestroy);
    // Only A's fresh frame is late; the connect sample and recovery samples are normal.
    const auto capture_a = [](void* ptr, MaaWSFrameInput* frame, MaaWSError* error) -> MaaWSBool {
        return static_cast<State*>(ptr)->captures == 1 ? late_frame(ptr, frame, error) : capture(ptr, frame, error);
    };
    const MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks), 0, connect_callback,
        timeout_a ? +capture_a : capture, release, inactive};
    const auto fail = [&](const char* phase) {
        MaaWSManagerGetLastError(manager.get(), &error);
        std::fprintf(stderr, "deadline isolation (%s) at %s: code=%u stage=%u connected=%d callbacks=%d/%d/%d/%d\n",
            timeout_a ? "late A" : "idle after A", phase, error.code, error.stage,
            MaaWSManagerSelectedUnitName(manager.get()) != nullptr, state.connects, state.captures, state.released, state.inactive);
        return false;
    };
    const auto take = [&](bool expected_pending) {
        MaaWSFrameHandle raw = nullptr;
        const bool taken = MaaWSManagerScreencap(manager.get(), &raw);
        const std::unique_ptr<void, decltype(&MaaWSFrameDestroy)> frame(raw, MaaWSFrameDestroy);
        MaaWSFrameSampleInfo sample {sizeof(sample)};
        return taken && frame && MaaWSFrameGetSampleInfo(frame.get(), &sample)
            && bool(sample.flags & MAA_WS_SAMPLE_CONNECT_PENDING) == expected_pending;
    };
    if (!manager || !MaaWSManagerRegisterCustomUnit(manager.get(), "test", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state)
        || !MaaWSManagerConnect(manager.get()) || !take(true)) return fail("initial connect/pending frame");

    if (timeout_a) {
        MaaWSFrameHandle raw = nullptr;
        const bool taken = MaaWSManagerScreencap(manager.get(), &raw);
        const std::unique_ptr<void, decltype(&MaaWSFrameDestroy)> frame(raw, MaaWSFrameDestroy);
        if (taken || frame || !MaaWSManagerGetLastError(manager.get(), &error)
            || error.code != MAA_WS_DEADLINE_EXCEEDED || error.stage != MAA_WS_STAGE_CAPTURE
            || MaaWSManagerSelectedUnitName(manager.get()) || state.captures != 2 || state.released != 2 || state.inactive != 1)
            return fail("A must time out and deactivate");
        if (!MaaWSManagerConnect(manager.get())) return fail("reconnect after A");
        // The new connect's deadline must not govern delivery of its retained frame.
        std::this_thread::sleep_until(std::chrono::steady_clock::now() + past_budget);
        if (!take(true)) return fail("pending frame after reconnect and idle");
    } else {
        if (!take(false)) return fail("A must deliver a fresh frame");
        // By B's start both the connection deadline and A's deadline have passed.
        std::this_thread::sleep_until(std::chrono::steady_clock::now() + past_budget);
    }
    if (!take(false) || !MaaWSManagerSelectedUnitName(manager.get())
        || state.connects != 1 + int(timeout_a) || state.inactive != int(timeout_a)
        || state.captures != 3 + int(timeout_a) || state.released != state.captures)
        return fail("B must deliver a fresh frame with its own budget");
    return true;
}

int main() {
    if (MaaWSGetAbiVersion() != 4) return 1;
#if defined(_WIN32)
    if (bool(MaaWSManagerGetAvailableMethods() & MAA_WS_METHOD_FRAMEPOOL) != bool(MWS_FRAMEPOOL_AVAILABLE)) return 1;
#endif
    MaaWSRuntimeInfo runtime {}; runtime.struct_size = sizeof(runtime);
    if (!MaaWSGetRuntimeInfo(&runtime) || runtime.abi_version != 4) return 2;
    MaaWSCaptureOptions options {}; options.struct_size = sizeof(options); options.target.struct_size = sizeof(options.target);
    options.target.type = MAA_WS_TARGET_CUSTOM; options.target.scope = MAA_WS_SCOPE_UNKNOWN; std::strcpy(options.target.source_key, "test");
    MaaWSError error {}; error.struct_size = sizeof(error);
    auto manager = MaaWSManagerCreate(&options, &error); if (!manager) return 3;
    State state;
    MaaWSCustomScreencapCallbacks callbacks {sizeof(callbacks),0,nullptr,capture,release,inactive};
    bool ok = MaaWSManagerRegisterCustomUnit(manager,"test",MAA_WS_SCOPE_UNKNOWN,0,&callbacks,&state) && MaaWSManagerConnect(manager);
    MaaWSFrameHandle first = nullptr, second = nullptr;
    ok = ok && MaaWSManagerScreencap(manager,&first);
    state.pixels[0] = 99;
    ok = ok && MaaWSManagerScreencap(manager,&second);
    MaaWSImageView a {}, b {}; a.struct_size = sizeof(a); b.struct_size = sizeof(b);
    MaaWSFrameSampleInfo sample {};sample.struct_size=sizeof(sample);
    ok = ok && MaaWSFrameGetSampleInfo(first,&sample) && sample.sample_id==0 && sample.sampled_at_ns==0
        && sample.flags==MAA_WS_SAMPLE_CONNECT_PENDING && sample.delivered_at_ns>0
        && sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_UNKNOWN && !sample.reserved && !sample.reserved2;
    ok = ok && MaaWSFrameGetImage(first,&a) && MaaWSFrameGetImage(second,&b) && a.data[0] == 10 && b.data[0] == 99 && a.step == 6 && a.channels == 3;
    state.wrong = true;
    MaaWSFrameHandle rejected = reinterpret_cast<void*>(1);
    ok = ok && !MaaWSManagerScreencap(manager,&rejected) && !rejected && MaaWSManagerGetLastError(manager,&error) && error.code == MAA_WS_SOURCE_MISMATCH;
    auto saved = error; MaaWSManagerGetLastError(manager,&error); ok = ok && std::memcmp(&error,&saved,sizeof(error)) == 0;
    state.wrong = false; state.short_data = true;
    ok = ok && !MaaWSManagerScreencap(manager,&rejected) && !rejected && MaaWSManagerGetLastError(manager,&error) && error.code == MAA_WS_INVALID_ARGUMENT;
    MaaWSManagerInactive(manager); MaaWSManagerInactive(manager);
    ok = ok && state.inactive == 1 && state.released == 4;
    MaaWSManagerDestroy(manager);
    ok = ok && MaaWSFrameGetSampleInfo(first,&sample) && sample.sample_id==0;
    ok = ok && a.data[0] == 10; // frame lifetime is independent of manager
    MaaWSFrameDestroy(first); MaaWSFrameDestroy(second);
    if (!ok) return 4;
    if (!cancelled_connect(options, State::CancelAt::Connect)) return 5;
    if (!cancelled_connect(options, State::CancelAt::Capture)) return 6;
    if (!provider_interrupt(options, MAA_WS_CANCELLED, false)) return 7;
    if (!provider_interrupt(options, MAA_WS_DEADLINE_EXCEEDED, false)) return 8;
    if (!provider_interrupt(options, MAA_WS_CANCELLED, true)) return 9;
    if (!provider_error_fields(options)) return 10;
    if (!deadline_isolation(options, false)) return 11;
    if (!deadline_isolation(options, true)) return 12;
    std::puts("ABI 4: frame lifetime, provider validation, callback cancellation and cross-operation deadlines OK");
}
