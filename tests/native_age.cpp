#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include "CaptureInternal.hpp"
#include "Windows/NativeSampleClock.hpp"
#include <cstdio>
#include "maa-capture/Logger.h"

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

bool mws::detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError&) {
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = target.type;
    info.scope = MAA_WS_SCOPE_SCREEN;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.pixel_width = info.pixel_height = 1;
    copy_text(info.source_key, "native-age");
    return true;
}
namespace mws {
struct ScreencapMgrTestAccess {
    static bool filtered(CaptureOptions options, uint64_t expected) {
        ScreencapMgr manager(options);
        manager.build_builtin_units();
        for (uint64_t bit = 1; bit <= Method_ScreenDC; bit <<= 1) {
            if (manager.units_.contains(method_name(bit)) != bool(expected & bit)) return false;
        }
        return true;
    }
};
}
namespace {
uint64_t now = 1100;
int calls;
uint64_t fixed_clock() { ++calls; return now; }
uint64_t expire_on_copy() { return ++calls == 1 ? 1100 : 1101; }
struct Output : mws::TargetScreencapBase {
    bool idle = false;
    explicit Output(bool cache) : TargetScreencapBase(mws::CaptureTarget::monitor("native-age"),
                                                     MAA_WS_METHOD_DXGI_DESKTOP_DUP, cache) {}
    std::optional<mws::Image> capture_image() override {
        if (idle) {
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "idle", method_);
            return {};
        }
        native_sampled_at_ns_ = 1000;
        return mws::Image(1, 1, 3);
    }
};
}

int main() {
    CHECK(MaaWSGetAbiVersion() == 4);
    mws::CaptureOperation op;
    mws::CaptureFrame frame {};
    frame.source.method = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    frame.sample.native_clock = MAA_WS_NATIVE_CLOCK_WINDOWS_QPC;
    frame.sample.native_sampled_at_ns = 1000;
    MaaWSError failure {};
    op.native_now_ns = fixed_clock;
    CHECK(op.accepts(frame, failure) && !calls);
    op.max_sample_age_ns = 1;
    CHECK(!op.accepts(frame, failure) && failure.code == MAA_WS_UNSUPPORTED_OPTION);
    std::printf("non-strict error: %s\n", failure.message);
    const bool non_strict = std::string_view(failure.message) == "Native sample age is unknown";
    op.max_sample_age_ns = 0;
    op.max_native_sample_age_ns = 100;
    CHECK(op.accepts(frame, failure));
    now = 1101;
    CHECK(!op.accepts(frame, failure) && failure.code == MAA_WS_STALE_FRAME);

    for (auto value : {0ULL, 999ULL, 1000ULL, 1099ULL, 1100ULL, 1101ULL, UINT64_MAX}) {
        now = value;
        CHECK(op.accepts(frame, failure) == (value >= 1000 && value <= 1100));
    }
    bool diagnostics = true;
    for (auto value : {0ULL, 999ULL, 1101ULL}) {
        now = value;
        CHECK(!op.accepts(frame, failure) && failure.code == MAA_WS_STALE_FRAME);
        std::printf("native clock %llu: %s\n", value, failure.message);
        diagnostics &= (std::string_view(failure.message) == "Native sample is too old") == (value == 1101);
    }
    now = UINT64_MAX;
    frame.sample.native_sampled_at_ns = now - 100;
    CHECK(op.accepts(frame, failure));
    --frame.sample.native_sampled_at_ns;
    CHECK(!op.accepts(frame, failure));
    frame.sample.native_sampled_at_ns = 1000;
    now = 1100;
    for (auto clock : {0u, 99u}) {
        frame.sample.native_clock = clock;
        CHECK(!op.accepts(frame, failure) && failure.code == MAA_WS_STALE_FRAME);
    }
    frame.sample.native_clock = MAA_WS_NATIVE_CLOCK_WINDOWS_QPC;
    for (auto method : {MAA_WS_METHOD_GDI, MAA_WS_METHOD_PRINTWINDOW, MAA_WS_METHOD_SCREENDC,
                        MAA_WS_METHOD_PIPEWIRE, MAA_WS_METHOD_DXGI_DESKTOP_DUP | MAA_WS_METHOD_GDI}) {
        frame.source.method = method;
        CHECK(!op.accepts(frame, failure) && failure.code == MAA_WS_STALE_FRAME);
    }
    frame.source.method = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    // A recent library timestamp must not rescue missing native evidence.
    frame.sample.sampled_at_ns = 1000;
    for (auto invalid : {mws::detail::native_counter_to_ns(1, 0), mws::detail::native_counter_to_ns(INT64_MAX, 1)}) {
        frame.sample.native_sampled_at_ns = invalid;
        CHECK(!op.accepts(frame, failure));
    }
    // One clock domain starts near 1000, the other uses the actual library epoch.
    for (unsigned bits = 0; bits < 8; ++bits) {
        op.policy_flags = bits & 1 ? MAA_WS_POLICY_FRESH_ONLY : 0;
        op.max_sample_age_ns = bits & 2 ? 1'000'000'000 : 0;
        op.max_native_sample_age_ns = bits & 4 ? 100 : 0;
        frame.sample.flags = MAA_WS_SAMPLE_NEW;
        frame.sample.sampled_at_ns = op.started_ns;
        frame.sample.native_sampled_at_ns = 1000;
        CHECK(op.accepts(frame, failure));
        frame.sample.native_sampled_at_ns = 999;
        CHECK(op.accepts(frame, failure) == !(bits & 4));
        frame.sample.native_sampled_at_ns = 1000;
        frame.sample.flags = MAA_WS_SAMPLE_REUSED;
        CHECK(op.accepts(frame, failure) == !(bits & 1));
        frame.sample.flags = MAA_WS_SAMPLE_NEW;
        frame.sample.sampled_at_ns = 1;
        CHECK(op.accepts(frame, failure) == !(bits & 3));
    }
    CHECK(mws::detail::qpc_now_ns() > 0);

    MaaWSCaptureOptions options {sizeof(options)};
    options.target = mws::CaptureTarget::monitor("native-age");
    options.methods = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    options.policy.max_native_sample_age_ns = 100;
    MaaWSError error {sizeof(error)};
    auto manager = MaaWSManagerCreate(&options, &error);
    std::printf("native age: feature=%d create=%d error=%u stage=%u\n",
                int(bool(MaaWSGetApiFeatures() & MAA_WS_FEATURE_NATIVE_SAMPLE_AGE)), !!manager, error.code, error.stage);
    CHECK(manager);
    MaaWSManagerDestroy(manager);
    using namespace mws;
    CHECK(ScreencapMgrTestAccess::filtered({CaptureTarget::monitor("native-age"), 0, options.policy}, Method_DXGI_DesktopDup));
    const auto window = CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS);
    for (auto method : {Method_GDI, Method_PrintWindow, Method_ScreenDC}) {
        const CaptureOptions unsupported {window, method, options.policy};
        CHECK(!validate_options(unsupported, error) && error.code == MAA_WS_UNSUPPORTED_OPTION);
        const CaptureOptions mixed {window, method | Method_DXGI_DesktopDup_Window, options.policy};
        CHECK(ScreencapMgrTestAccess::filtered(mixed, Method_DXGI_DesktopDup_Window));
    }
    CaptureOptions automatic {window, 0, options.policy};
    const auto fp = MWS_FRAMEPOOL_AVAILABLE ? Method_FramePool : 0;
    CHECK(ScreencapMgrTestAccess::filtered(automatic, Method_DXGI_DesktopDup_Window | fp));
    automatic.policy.flags = MAA_WS_POLICY_STRICT_BACKGROUND;
    if (fp) {
        CHECK(ScreencapMgrTestAccess::filtered(automatic, Method_FramePool));
        CHECK(ScreencapMgrTestAccess::filtered({window, Method_FramePool | Method_GDI, options.policy}, Method_FramePool));
        CHECK(ScreencapMgrTestAccess::filtered({window, Method_FramePool | Method_DXGI_DesktopDup_Window, options.policy},
                                             Method_FramePool | Method_DXGI_DesktopDup_Window));
    } else {
        CHECK(!validate_options(automatic, error) && error.code == MAA_WS_UNSUPPORTED_OPTION);
        automatic.methods = Method_FramePool;
        CHECK(!validate_options(automatic, error) && error.code == MAA_WS_METHOD_UNAVAILABLE);
    }
    bool method_priority = true;
    if (!fp) {
        automatic.policy.flags = MAA_WS_POLICY_FRAMEPOOL_CACHE;
        CHECK(!validate_options(automatic, error));
        std::printf("unbuilt FramePool with cache: %u\n", error.code);
        method_priority = error.code == MAA_WS_METHOD_UNAVAILABLE;
        automatic.policy.max_native_sample_age_ns = 0;
        CHECK(!validate_options(automatic, error) && error.code == MAA_WS_UNSUPPORTED_OPTION);
    }
    options.target = window;
    options.methods = MAA_WS_METHOD_FRAMEPOOL;
    options.policy.flags = MAA_WS_POLICY_PIPEWIRE_CACHE;
    CHECK(!MaaWSManagerCreate(&options, &error) && error.stage == MAA_WS_STAGE_CREATE &&
          error.code == (fp ? MAA_WS_UNSUPPORTED_OPTION : MAA_WS_METHOD_UNAVAILABLE));
    options.policy.flags |= 1ULL << 63;
    CHECK(!MaaWSManagerCreate(&options, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    options.policy.flags = MAA_WS_POLICY_PIPEWIRE_CACHE;
    options.reserved = 1;
    CHECK(!MaaWSManagerCreate(&options, &error) && error.code == MAA_WS_INVALID_ARGUMENT);
    options.reserved = 0;
    options.policy.max_native_sample_age_ns = 0;
    CHECK(!MaaWSManagerCreate(&options, &error) && error.code == MAA_WS_UNSUPPORTED_OPTION);

    static std::string invalidation;
    for (bool cache : {false, true}) {
        Output out(cache);
        auto strict = std::make_shared<CaptureOperation>();
        strict->max_native_sample_age_ns = 100;
        strict->native_now_ns = expire_on_copy;
        out.set_operation(strict);
        calls = 0;
        CHECK(!out.screencap() && out.last_error().code == MAA_WS_STALE_FRAME);
        if (!cache) continue;
        out.idle = true;
        CHECK(!out.screencap() && out.last_error().code == MAA_WS_TIMEOUT);
        out.idle = false;
        strict->native_now_ns = fixed_clock;
        CHECK(out.screencap());
        out.enable_diagnostics(true);
        g_log_sink = [](LogLevel, const std::string& line) { invalidation = line; };
        out.idle = true;
        calls = 0;
        strict->native_now_ns = expire_on_copy;
        CHECK(!out.screencap() && out.last_error().code == MAA_WS_STALE_FRAME);
    }
    std::printf("invalidation: %s\n", invalidation.c_str());
    CHECK(non_strict && diagnostics && method_priority);
    CHECK(invalidation.find("reason=freshness") != std::string::npos);
    CHECK(MaaWSGetApiFeatures() & MAA_WS_FEATURE_NATIVE_SAMPLE_AGE);
    return 0;
}
