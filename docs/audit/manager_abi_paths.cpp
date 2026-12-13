#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return false; } } while (0)

namespace mws {
struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& manager, const char* name, std::shared_ptr<ScreencapBase> unit) {
        manager.units_.emplace(name, std::move(unit));
    }
};
}

struct Unit : mws::ScreencapBase {
    bool fail_capture = false, fail_release = false, throw_prepare = false, throw_clear = false;
    bool active = false;
    int samples = 0, releases = 0, cleared = 0;

    void enable_diagnostics(bool enabled) override {
        if (throw_prepare) { active = true; throw std::runtime_error("prepare"); }
        ScreencapBase::enable_diagnostics(enabled);
    }
    void set_operation(std::shared_ptr<mws::CaptureOperation> operation) override {
        if (!operation) {
            ++cleared;
            if (throw_clear) throw std::runtime_error("clear");
        }
        ScreencapBase::set_operation(std::move(operation));
    }
    std::optional<mws::CaptureFrame> screencap() override {
        ++samples;
        active = true;
        if (fail_capture) {
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "sample");
            return {};
        }
        MaaWSFrameInfo info {};
        info.struct_size = sizeof(info);
        info.target_type = MAA_WS_TARGET_CUSTOM;
        info.scope = MAA_WS_SCOPE_UNKNOWN;
        mws::copy_text(info.source_key, "test");
        return mws::CaptureFrame {mws::Image(1, 1, 3), info};
    }
    bool release_resources() override {
        ++releases;
        if (fail_release) {
            error_ = mws::capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CAPTURE, "release");
            return false;
        }
        active = false;
        return true;
    }
};

static bool manager_paths() {
    using namespace mws;
    {
        auto first = std::make_shared<Unit>(), unvisited = std::make_shared<Unit>();
        first->fail_capture = first->fail_release = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        // The public custom API accepts one provider; injection represents the multi-backend scheduler.
        ScreencapMgrTestAccess::add(manager, "a", first);
        ScreencapMgrTestAccess::add(manager, "b", unvisited);
        CHECK(!manager.connect() && !manager.connected());
        CHECK(first->samples == 1 && first->releases == 2 && first->active);
        CHECK(unvisited->samples == 0 && unvisited->releases == 1 && unvisited->cleared == 1);
        CHECK(manager.last_error().code == MAA_WS_PERMISSION_DENIED);
        std::puts("multi-candidate abort: attempted/released=1/2, unvisited/released=0/1, sample error overwritten");
    }
    {
        auto unit = std::make_shared<Unit>();
        unit->throw_prepare = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        bool caught = false;
        try { (void)manager.connect(); } catch (const std::runtime_error&) { caught = true; }
        CHECK(caught && !manager.connected() && unit->active && !unit->releases);
        CHECK(!manager.cancellation_handle()->request());
        manager.inactive();
        CHECK(!unit->active && unit->releases == 1);
        std::puts("prepare hook throws: disconnected but provider stays active until explicit cleanup");
    }
    for (bool fail : {false, true}) {
        auto unit = std::make_shared<Unit>();
        unit->fail_capture = fail;
        unit->throw_clear = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(manager.connect() != fail);
        CHECK(manager.last_error().code == MAA_WS_INTERNAL_ERROR && manager.last_error().stage == MAA_WS_STAGE_CAPTURE);
        if (!fail) CHECK(manager.connected() && manager.screencap());
        else CHECK(!manager.connected());
        std::printf("operation cleanup hook throws: connect=%s, last_error=INTERNAL/CAPTURE\n", fail ? "false" : "true");
    }
    return true;
}

template <typename T> static T sized() {
    T result {};
    result.struct_size = sizeof(T);
    return result;
}

struct Provider {
    enum Mode { Valid, WrongSource, InvalidError, UncheckedFields, CallbackCancelled };
    Mode mode = Valid;
    bool connect_ok = true, signal_accepted = false;
    MaaWSCancelHandle signal_during_connect = nullptr;
    int connects = 0, captures = 0, releases = 0, stops = 0;
    uint8_t pixels[3] {1, 2, 3};
};
static MaaWSBool connect_callback(void* ctx) {
    auto& p = *static_cast<Provider*>(ctx);
    ++p.connects;
    if (p.signal_during_connect) p.signal_accepted = MaaWSCancelRequest(p.signal_during_connect);
    return p.connect_ok;
}
static MaaWSBool capture_callback(void* ctx, MaaWSFrameInput* frame, MaaWSError* error) {
    auto& p = *static_cast<Provider*>(ctx);
    ++p.captures;
    if (p.mode >= Provider::InvalidError) {
        error->code = p.mode == Provider::CallbackCancelled ? MAA_WS_CANCELLED : MAA_WS_TIMEOUT;
        error->stage = p.mode == Provider::UncheckedFields ? 999 : MAA_WS_STAGE_CALLBACK;
        error->reserved = p.mode == Provider::UncheckedFields ? 7 : 0;
        error->method = p.mode == Provider::UncheckedFields ? (1ULL << 63) : 0;
        if (p.mode == Provider::InvalidError) error->struct_size--;
        return 0;
    }
    frame->image = {sizeof(MaaWSImageView), 1, 1, 3, 3, 3, p.pixels};
    frame->info.target_type = MAA_WS_TARGET_CUSTOM;
    frame->info.scope = MAA_WS_SCOPE_UNKNOWN;
    std::strcpy(frame->info.source_key, p.mode == Provider::WrongSource ? "other" : "test");
    return 1;
}
static void release_callback(void* ctx) { ++static_cast<Provider*>(ctx)->releases; }
static void inactive_callback(void* ctx) { ++static_cast<Provider*>(ctx)->stops; }

#if defined(_WIN32)
static bool windows_selection() {
    auto options = sized<MaaWSCaptureOptions>();
    auto policy = sized<MaaWSAdvancedCapturePolicy>();
    auto error = sized<MaaWSError>();
    const auto features = MaaWSGetApiFeatures();
    const auto available = MaaWSManagerGetAvailableMethods();
    const bool has_framepool = (available & MAA_WS_METHOD_FRAMEPOOL) != 0;
    CHECK(has_framepool == bool(features & MAA_WS_FEATURE_FRAMEPOOL_CACHE));
    auto capability = sized<MaaWSMethodCapabilities>();
    auto behavior = sized<MaaWSMethodBehavior>();
    CHECK(MaaWSGetMethodCapabilities(MAA_WS_METHOD_FRAMEPOOL, &capability, &error));
    CHECK(bool(capability.available) == has_framepool && capability.scopes == MAA_WS_SCOPE_WINDOW);
    CHECK(MaaWSGetMethodBehavior(MAA_WS_METHOD_FRAMEPOOL, &behavior, &error) && (behavior.flags & MAA_WS_BEHAVIOR_NO_ACTIVATE));

    struct Case { uint64_t methods, flags; uint32_t expected; };
    const auto check_creates = [&](const auto& target, const auto& cases) {
        options.target = target;
        for (const auto& c : cases) {
            options.methods = c.methods; policy.flags = c.flags;
            const auto handle = MaaWSManagerCreateAdvanced(&options, &policy, &error);
            CHECK(bool(handle) == (c.expected == MAA_WS_OK) && error.code == c.expected);
            MaaWSManagerDestroy(handle);
        }
        return true;
    };
    const Case window_cases[] {
        {MAA_WS_METHOD_AUTO, 0, MAA_WS_OK},
        {MAA_WS_METHOD_FRAMEPOOL, 0, has_framepool ? MAA_WS_OK : MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_GDI | MAA_WS_METHOD_FRAMEPOOL, 0, has_framepool ? MAA_WS_OK : MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_GDI | (1ULL << 63), 0, MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP, 0, MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_SCREENDC, MAA_WS_POLICY_STRICT_BACKGROUND, MAA_WS_UNSUPPORTED_OPTION},
        {MAA_WS_METHOD_GDI | MAA_WS_METHOD_SCREENDC, MAA_WS_POLICY_STRICT_BACKGROUND, MAA_WS_OK},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW | MAA_WS_METHOD_GDI, MAA_WS_POLICY_DXGI_CACHE, MAA_WS_OK},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW | MAA_WS_METHOD_GDI, MAA_WS_POLICY_DXGI_CACHE | MAA_WS_POLICY_STRICT_BACKGROUND, MAA_WS_UNSUPPORTED_OPTION},
        {MAA_WS_METHOD_AUTO, MAA_WS_POLICY_FRAMEPOOL_CACHE, has_framepool ? MAA_WS_OK : MAA_WS_UNSUPPORTED_OPTION},
        {MAA_WS_METHOD_GDI, MAA_WS_POLICY_FRAMEPOOL_CACHE, MAA_WS_UNSUPPORTED_OPTION},
    };
    const Case monitor_cases[] {
        {MAA_WS_METHOD_AUTO, 0, MAA_WS_OK},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP, MAA_WS_POLICY_DXGI_CACHE | MAA_WS_POLICY_STRICT_BACKGROUND, MAA_WS_OK},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW, 0, MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_DXGI_DESKTOP_DUP | MAA_WS_METHOD_GDI, 0, MAA_WS_METHOD_UNAVAILABLE},
        {MAA_WS_METHOD_AUTO, MAA_WS_POLICY_FRAMEPOOL_CACHE, MAA_WS_UNSUPPORTED_OPTION},
    };
    // Creation validates shape and compiled capabilities, not native lifetime. Never connect these synthetic targets.
    CHECK(check_creates(mws::CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS), window_cases));
    CHECK(check_creates(mws::CaptureTarget::monitor("synthetic-monitor"), monitor_cases));
    const Case alien_cases[] {{MAA_WS_METHOD_AUTO, 0, MAA_WS_UNSUPPORTED_OPTION}};
    CHECK(check_creates(mws::CaptureTarget::window(1, MAA_WS_PLATFORM_MACOS), alien_cases));
    CHECK(check_creates(mws::CaptureTarget::pipewire(-1, 1), alien_cases));
    CHECK(check_creates(mws::CaptureTarget::wlr("synthetic", 0), alien_cases));
    std::printf("Windows option validation: 19 cases, FramePool=%s\n", has_framepool ? "enabled" : "disabled");
    return true;
}
#endif

static bool abi_paths() {
    auto options = sized<MaaWSCaptureOptions>();
    options.target = mws::CaptureTarget::custom("test");
    auto old = sized<MaaWSCapturePolicy>();
    auto advanced = sized<MaaWSAdvancedCapturePolicy>();
    auto error = sized<MaaWSError>();
    CHECK(MaaWSGetAbiVersion() == 2 && (MaaWSGetApiFeatures() & MAA_WS_FEATURE_ADVANCED_POLICY));
    auto baseline = MaaWSManagerCreate(&options, &error);
    auto with_policy = MaaWSManagerCreateWithPolicy(&options, &old, &error);
    auto with_advanced = MaaWSManagerCreateAdvanced(&options, &advanced, &error);
    CHECK(baseline && with_policy && with_advanced);
    MaaWSManagerDestroy(with_policy);
    MaaWSManagerDestroy(with_advanced);
    old.struct_size += 8;
    CHECK(!MaaWSManagerCreateWithPolicy(&options, &old, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    old = sized<MaaWSCapturePolicy>(); old.flags = MAA_WS_POLICY_DIAGNOSTICS;
    CHECK(!MaaWSManagerCreateWithPolicy(&options, &old, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    advanced.flags = MAA_WS_POLICY_DIAGNOSTICS;
    with_advanced = MaaWSManagerCreateAdvanced(&options, &advanced, &error);
    CHECK(with_advanced);
    MaaWSManagerDestroy(with_advanced);
    advanced.flags = MAA_WS_POLICY_FRESH_ONLY;
    CHECK(!MaaWSManagerCreateAdvanced(&options, &advanced, &error) && error.code == MAA_WS_UNSUPPORTED_OPTION);
    advanced.flags = 0; advanced.reserved = 1;
    CHECK(!MaaWSManagerCreateAdvanced(&options, &advanced, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    auto bad_opt = options; bad_opt.target.struct_size--;
    CHECK(!MaaWSManagerCreate(&bad_opt, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    auto bad_error = sized<MaaWSError>(); bad_error.struct_size--; bad_error.code = 123;
    CHECK(!MaaWSManagerCreate(nullptr, &bad_error) && bad_error.code == 123);

    Provider state;
    state.connect_ok = false;
    MaaWSCustomScreencapCallbacks cb {sizeof(cb), 0, connect_callback, capture_callback, release_callback, inactive_callback};
    CHECK(MaaWSManagerRegisterCustomUnit(baseline, "test", MAA_WS_SCOPE_UNKNOWN, 0, &cb, &state));
    cb = {}; // The table is copied; context remains valid until destruction.
    CHECK(!MaaWSManagerConnect(baseline) && state.connects == 1 && !state.captures && !state.releases && state.stops == 1);
    CHECK(MaaWSManagerGetLastError(baseline, &error) && error.code == MAA_WS_CAPTURE_FAILED && error.stage == MAA_WS_STAGE_CALLBACK);
    state.connect_ok = true;
    CHECK(MaaWSManagerConnect(baseline) && state.captures == 1 && state.releases == 1);
    MaaWSFrameHandle pending = nullptr;
    CHECK(MaaWSManagerScreencap(baseline, &pending) && pending && state.captures == 1);
    CHECK(MaaWSManagerGetLastError(baseline, &error) && error.code == MAA_WS_CAPTURE_FAILED); // sticky across success
    auto image = sized<MaaWSImageView>();
    CHECK(MaaWSFrameGetImage(pending, &image) && image.data_size == 3 && image.step == 3);
    auto info = sized<MaaWSFrameInfo>(); info.struct_size++; info.frame_id = 123;
    CHECK(!MaaWSFrameGetInfo(pending, &info) && info.frame_id == 123);

    for (auto mode : {Provider::WrongSource, Provider::InvalidError, Provider::UncheckedFields, Provider::CallbackCancelled}) {
        state.mode = mode;
        const auto released = state.releases;
        MaaWSFrameHandle out = pending;
        CHECK(!MaaWSManagerScreencap(baseline, &out) && !out && state.releases == released + 1);
        CHECK(MaaWSManagerGetLastError(baseline, &error));
        if (mode == Provider::WrongSource) CHECK(error.code == MAA_WS_SOURCE_MISMATCH);
        if (mode == Provider::InvalidError) CHECK(error.code == MAA_WS_CAPTURE_FAILED);
        if (mode == Provider::UncheckedFields) CHECK(error.code == MAA_WS_TIMEOUT && error.stage == 999 && error.reserved == 7 && error.method == (1ULL << 63));
        if (mode == Provider::CallbackCancelled) CHECK(error.code == MAA_WS_CANCELLED && !MaaWSManagerSelectedUnitName(baseline) && state.stops == 2);
        else CHECK(MaaWSManagerSelectedUnitName(baseline));
    }
    MaaWSManagerDestroy(baseline);
    CHECK(state.stops == 2 && state.captures == 5 && state.releases == 5 && image.data[0] == 1);
    MaaWSFrameDestroy(pending);

    auto during_connect = MaaWSManagerCreate(&options, &error);
    CHECK(during_connect);
    Provider cancel_state;
    cancel_state.signal_during_connect = MaaWSManagerGetCancellationHandle(during_connect);
    CHECK(cancel_state.signal_during_connect);
    cb = {sizeof(cb), 0, connect_callback, capture_callback, release_callback, inactive_callback};
    CHECK(MaaWSManagerRegisterCustomUnit(during_connect, "test", MAA_WS_SCOPE_UNKNOWN, 0, &cb, &cancel_state));
    CHECK(!MaaWSManagerConnect(during_connect) && cancel_state.signal_accepted);
    CHECK(cancel_state.connects == 1 && cancel_state.captures == 1 && cancel_state.releases == 1 && cancel_state.stops == 1);
    CHECK(MaaWSManagerGetLastError(during_connect, &error) && error.code == MAA_WS_CANCELLED && error.stage == MAA_WS_STAGE_CONNECT);
    CHECK(!MaaWSManagerSelectedUnitName(during_connect));
    MaaWSManagerDestroy(during_connect);
    CHECK(!MaaWSCancelRequest(cancel_state.signal_during_connect));
    MaaWSCancelHandleDestroy(cancel_state.signal_during_connect);
    std::puts("C ABI: three entry points checked; release once per capture; unchecked provider error fields; provider CANCELLED closes manager");
    std::puts("C ABI: connect callback requests cancellation; capture still invoked and released, no frame published");
    return true;
}

int main() {
#if defined(_WIN32)
    if (!windows_selection()) return 1;
#endif
    return manager_paths() && abi_paths() ? 0 : 1;
}
