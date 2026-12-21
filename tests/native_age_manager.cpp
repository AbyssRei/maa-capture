#include "maa-capture/ScreencapMgr.h"
#ifdef MWS_TEST_SOURCE_RESOLVER
#include "../source/CaptureInternal.hpp"
#endif

#include <cstdio>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
constexpr uint64_t native_start = 1'000'000;
constexpr uint64_t age_limit = 100;
constexpr uint64_t method = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
constexpr auto monitor_key = "win32:session:0:1:1";
uint64_t native_now = native_start;
}

namespace mws {
#ifdef MWS_TEST_SOURCE_RESOLVER
bool detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError&) {
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = target.type;
    info.scope = MAA_WS_SCOPE_SCREEN;
    info.verification = MAA_WS_VERIFY_SAMPLED;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.pixel_width = info.pixel_height = 1;
    copy_text(info.source_key, target.source_key);
    return true;
}
#endif

// Only the Manager translation unit in this test executable uses this clock.
uint64_t test_native_now_ns() { return native_now; }

struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& manager, const char* key, std::shared_ptr<ScreencapBase> unit) {
        manager.units_[key] = std::move(unit);
    }
};
}

namespace {
using namespace mws;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #x); return false; } } while (0)

// Script the boundary at which the DXGI backend hands a sample to Manager.
// Bind the canonical method name so Manager never starts a real desktop grab.
// This suite does not exercise DXGI acquisition, source resolution, or the
// backend's cache implementation. In particular it does not pre-filter age.
class ScriptedDxgi final : public ScreencapBase {
public:
    uint64_t next_native_ns = native_start;
    unsigned pulls = 0, releases = 0;
    bool replay = false, fail_release = false, timeout = false;
    std::function<void(CaptureOperation&)> on_pull, on_unbind;

    std::optional<CaptureFrame> screencap() override {
        ++pulls;
        if (on_pull) on_pull(*operation_);
        if (timeout) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "No new sample", method);
            return {};
        }
        if (replay) {
            if (!last_new_) {
                error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "No scripted sample to replay", method);
                return {};
            }
            auto result = *last_new_;
            result.sample.flags = MAA_WS_SAMPLE_REUSED;
            return result;
        }
        CaptureFrame result {Image(1, 1, 3)};
        result.image.data[0] = static_cast<uint8_t>(pulls);
        auto& source = result.source;
        source.struct_size = sizeof(source);
        source.target_type = MAA_WS_TARGET_MONITOR;
        source.method = method;
        source.scope = MAA_WS_SCOPE_SCREEN;
        source.verification = MAA_WS_VERIFY_SAMPLED;
        source.pixel_semantics = MAA_WS_PIXELS_NATIVE;
        source.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY;
        source.coordinate_space = MAA_WS_SPACE_DESKTOP;
        source.coordinate_unit = MAA_WS_UNIT_PHYSICAL_PIXEL;
        source.axis = MAA_WS_AXIS_X_RIGHT_Y_DOWN;
        source.pixel_width = source.pixel_height = 1;
        source.content_rect = source.desktop_rect = {0, 0, 1, 1};
        source.timestamp_ns = capture_clock_ns();
        copy_text(source.source_key, monitor_key);
        result.sample = {sizeof(MaaWSFrameSampleInfo), MAA_WS_SAMPLE_NEW, pulls, source.timestamp_ns, 0, session_,
                         next_native_ns, MAA_WS_NATIVE_CLOCK_WINDOWS_QPC};
        last_new_ = result;
        return result;
    }

    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        auto old = operation_;
        ScreencapBase::set_operation(std::move(operation));
        if (!operation_ && old && on_unbind) on_unbind(*old);
    }

    bool release_resources() override {
        ++releases;
        if (fail_release) {
            error_ = capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CAPTURE, "Scripted DXGI cleanup failure", method);
            return false;
        }
        last_new_.reset();
        ++session_;
        return true;
    }

private:
    uint64_t session_ = 1;
    std::optional<CaptureFrame> last_new_;
};

CaptureOptions options() {
    CaptureOptions result {CaptureTarget::monitor(monitor_key), method};
    result.target.platform = MAA_WS_PLATFORM_WINDOWS;
    result.policy.flags = MAA_WS_POLICY_DXGI_CACHE;
    result.policy.max_native_sample_age_ns = age_limit;
    return result;
}

template<class Backend = ScriptedDxgi>
struct ManagerFixture {
    explicit ManagerFixture(CaptureOptions config = options()) : manager(std::move(config)) {
        ScreencapMgrTestAccess::add(manager, method_name(method), unit);
    }

    ScreencapMgr manager;
    std::shared_ptr<Backend> unit = std::make_shared<Backend>();
};

bool error_is(const ScreencapMgr& manager, uint32_t code, uint32_t stage, bool check_method = true) {
    const auto& error = manager.last_error();
    if (error.code == code && error.stage == stage && (!check_method || error.method == method)) return true;
    std::fprintf(stderr, "expected error=%u stage=%u, got error=%u stage=%u method=%llu: %s\n",
                 code, stage, error.code, error.stage, static_cast<unsigned long long>(error.method), error.message);
    return false;
}

bool delivered(const std::optional<CaptureFrame>& frame, uint64_t delivery_id, uint64_t sample_id,
               uint32_t flags, uint64_t native_ns) {
    return frame && frame->source.frame_id == delivery_id && frame->source.method == method &&
           frame->sample.flags == flags && frame->sample.sample_id == sample_id &&
           frame->sample.native_sampled_at_ns == native_ns && frame->sample.native_clock == MAA_WS_NATIVE_CLOCK_WINDOWS_QPC &&
           frame->sample.delivered_at_ns && !frame->image.empty() && frame->image.data[0] == sample_id;
}

bool legacy_rejected_candidate_keeps_provider_error(bool cancel, bool throwing) {
    auto config = options();
    config.policy.max_native_sample_age_ns = 0;
    ManagerFixture fixture(config);
    auto& [manager, unit] = fixture;
    unit->timeout = true;
    bool requested = false;
    unit->on_unbind = [&](CaptureOperation& op) {
        if (cancel) requested = manager.cancellation_handle()->request();
        else op.deadline_ns = 0;
        if (throwing) throw std::runtime_error("unbind after provider timeout");
    };
    // A rejected single candidate historically exposes the original provider
    // error (including its capture stage), even if unbinding interrupts it.
    CHECK(!manager.connect() && !manager.connected() && manager.selected_unit_name().empty());
    CHECK(unit->pulls == 1 && unit->releases == 1 && requested == cancel);
    CHECK(!manager.cancellation_handle()->request());
    CHECK(error_is(manager, MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE));
    CHECK(std::string_view(manager.last_error().message) == "No new sample");
    if (throwing) {
        CHECK(!manager.connect() && error_is(manager, MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT, false));
        CHECK(unit->pulls == 1 && unit->releases == 1);
    }
    return true;
}

bool legacy_capture_provider_error_at_unbind(bool cancel, bool throwing) {
    native_now = native_start;
    auto config = options();
    config.policy.max_native_sample_age_ns = 0;
    ManagerFixture fixture(config);
    auto& [manager, unit] = fixture;
    CHECK(manager.connect() && manager.screencap());
    unit->timeout = true;
    bool requested = false;
    unit->on_unbind = [&](CaptureOperation& op) {
        if (cancel) requested = manager.cancellation_handle()->request();
        else op.deadline_ns = 0;
        if (throwing) throw std::runtime_error("unbind after provider timeout");
    };
    CHECK(!manager.screencap() && !manager.connected() && manager.selected_unit_name().empty());
    CHECK(unit->pulls == 2 && unit->releases == 1 && requested == cancel);
    CHECK(!manager.cancellation_handle()->request());
    // A successful unbind still leads to an operation check. A throwing
    // unbind has historically preserved the provider error instead.
    CHECK(error_is(manager, throwing ? MAA_WS_TIMEOUT : (cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED),
                   MAA_WS_STAGE_CAPTURE));
    if (throwing) {
        CHECK(std::string_view(manager.last_error().message) == "No new sample");
        CHECK(!manager.connect() && error_is(manager, MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT, false));
        CHECK(unit->pulls == 2 && unit->releases == 1);
    } else {
        unit->on_unbind = {};
        unit->timeout = false;
        CHECK(manager.connect());
        CHECK(delivered(manager.screencap(), 2, 3, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start));
    }
    return true;
}

bool capture_deadline_then_cancel_at_unbind(bool strict_native_age) {
    native_now = native_start;
    auto config = options();
    if (!strict_native_age) config.policy.max_native_sample_age_ns = 0;
    ManagerFixture fixture(config);
    auto& [manager, unit] = fixture;
    CHECK(manager.connect() && manager.screencap());
    unit->on_pull = [](CaptureOperation& op) { op.deadline_ns = 0; };
    bool requested = false;
    unit->on_unbind = [&](CaptureOperation&) { requested = manager.cancellation_handle()->request(); };
    CHECK(!manager.screencap() && !manager.connected() && manager.selected_unit_name().empty());
    CHECK(unit->pulls == 2 && unit->releases == 1 && requested);
    CHECK(!manager.cancellation_handle()->request());
    CHECK(error_is(manager, strict_native_age ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED, MAA_WS_STAGE_CAPTURE));
    return true;
}

bool legacy_capture_delivers_aged_pending_and_replay() {
    native_now = native_start;
    auto config = options();
    config.policy.max_native_sample_age_ns = 0;
    config.policy.max_sample_age_ns = UINT64_MAX; // Keep the library-clock policy enabled.
    ManagerFixture fixture(config);
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    native_now += age_limit + 1;
    CHECK(delivered(manager.screencap(), 1, 1, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start));
    unit->replay = true;
    CHECK(delivered(manager.screencap(), 2, 1, MAA_WS_SAMPLE_REUSED, native_start));
    CHECK(unit->pulls == 2 && unit->releases == 0);
    return true;
}

bool single_candidate_commit() {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    const auto key = method_name(method);
    unit->on_unbind = [](CaptureOperation&) { ++native_now; };
    // The sample was exactly at the limit before unbind and stale afterwards.
    CHECK(!manager.connect() && !manager.connected() && manager.selected_unit_name().empty());
    CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CONNECT));
    CHECK(unit->pulls == 1 && unit->releases == 1);
    CHECK(!manager.cancellation_handle()->request());

    unit->on_unbind = {};
    unit->next_native_ns = native_start + 1; // Equality is allowed at both commits.
    CHECK(manager.connect() && manager.selected_unit_name() == key);
    CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start + 1));
    CHECK(unit->pulls == 2); // The accepted first sample was delivered, not resampled.
    return true;
}

bool multiple_candidate_commits() {
    for (bool expire_final : {false, true}) {
        native_now = native_start + age_limit;
        ManagerFixture fixture;
        auto& [manager, stale_trial] = fixture;
        auto finalist = std::make_shared<ScriptedDxgi>();
        // Two instances of the same authorized monitor method. Do not depend on
        // which candidate wins a wall-clock speed comparison.
        static constexpr auto final_key = "DXGI_DesktopDup/second";
        ScreencapMgrTestAccess::add(manager, final_key, finalist);
        stale_trial->on_unbind = [&](CaptureOperation&) {
            if (stale_trial->pulls == 1) {
                ++native_now;
                // If incorrectly admitted to final selection, this candidate
                // could now return a fresh sample and incorrectly connect.
                stale_trial->next_native_ns = native_now;
            }
        };
        finalist->next_native_ns = native_start + 1;
        finalist->on_unbind = [&](CaptureOperation&) {
            if (expire_final && finalist->pulls == 2) ++native_now;
        };
        CHECK(manager.connect() == !expire_final);
        CHECK(stale_trial->pulls == 1 && stale_trial->releases == 1);
        CHECK(finalist->pulls == 2);
        if (expire_final) {
            CHECK(!manager.connected() && manager.selected_unit_name().empty() && finalist->releases == 2);
            CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CONNECT));
        } else {
            CHECK(manager.connected() && manager.selected_unit_name() == final_key && finalist->releases == 1);
            CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start + 1));
        }
    }
    return true;
}

bool expired_pending_resamples() {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect() && unit->pulls == 1);
    ++native_now;
    unit->next_native_ns = native_now;
    CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_NEW, native_start + age_limit + 1));
    CHECK(unit->pulls == 2 && unit->releases == 0);
    return true;
}

bool pending_expires_during_unbind() {
    native_now = native_start + age_limit;
    auto config = options();
    config.policy.capture_timeout_ns = 5'000'000'000;
    ManagerFixture fixture(config);
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    uint64_t epoch = 0, deadline = 0;
    int unbinds = 0;
    bool same_operation = false;
    unit->on_unbind = [&](CaptureOperation& op) {
        if (++unbinds == 1) {
            epoch = op.epoch;
            deadline = op.deadline_ns;
            unit->next_native_ns = ++native_now;
        } else same_operation = op.epoch == epoch && op.deadline_ns == deadline;
    };
    CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_NEW, native_start + age_limit + 1));
    CHECK(manager.connected() && unit->pulls == 2 && unbinds == 2 && same_operation);
    return true;
}

bool pending_retry_failure() {
    for (auto code : {MAA_WS_TIMEOUT, MAA_WS_CANCELLED, MAA_WS_DEADLINE_EXCEEDED}) {
        native_now = native_start + age_limit;
        ManagerFixture fixture;
        auto& [manager, unit] = fixture;
        CHECK(manager.connect());
        unit->timeout = true;
        unit->on_unbind = [&](CaptureOperation& operation) {
            ++native_now;
            if (code == MAA_WS_CANCELLED) manager.cancellation_handle()->request();
            if (code == MAA_WS_DEADLINE_EXCEEDED) operation.deadline_ns = 0;
        };
        CHECK(!manager.screencap() && error_is(manager, code, MAA_WS_STAGE_CAPTURE));
        CHECK(unit->pulls == (code == MAA_WS_TIMEOUT ? 2 : 1));
        CHECK(manager.connected() == (code == MAA_WS_TIMEOUT));
    }
    return true;
}

#ifdef MWS_TEST_SOURCE_RESOLVER
// Only native acquisition is scripted: cache seeding, replay and freshness
// decisions all run in the actual shared native capture transaction.
class CachedDxgi final : public TargetScreencapBase {
public:
    CachedDxgi() : TargetScreencapBase(CaptureTarget::monitor(monitor_key), method, true) {}
    uint64_t next_native_ns = native_start;
    unsigned pulls = 0, releases = 0;
    bool idle = false;
    bool expire_on_unbind = false;

    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        const bool unbind = !operation && operation_;
        TargetScreencapBase::set_operation(std::move(operation));
        if (unbind && std::exchange(expire_on_unbind, false)) ++native_now;
    }

    bool release_resources() override {
        ++releases;
        invalidate_session();
        return true;
    }

private:
    uint8_t emitted_ = 0;

    std::optional<Image> capture_image() override {
        ++pulls;
        if (idle) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "No new cached DXGI sample", method_, -7, "HRESULT");
            return {};
        }
        native_sampled_at_ns_ = next_native_ns;
        Image image(1, 1, 3);
        image.data[0] = ++emitted_;
        return image;
    }
};

bool stale_pending_with_public_cache_keeps_timeout(bool expire_on_unbind) {
    native_now = native_start + age_limit;
    ManagerFixture<CachedDxgi> fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect() && unit->pulls == 1);
    unit->idle = true;
    unit->expire_on_unbind = expire_on_unbind;
    if (!expire_on_unbind) ++native_now;

    CHECK(!manager.screencap());
    CHECK(error_is(manager, MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE));
    const auto& error = manager.last_error();
    CHECK(error.native_code == -7 && std::string_view(error.native_domain) == "HRESULT");
    CHECK(std::string_view(error.message) == "No new cached DXGI sample");
    CHECK(manager.connected() && unit->pulls == 2 && unit->releases == 0);
    CHECK(!manager.cancellation_handle()->request());

    // Excluding the staged sample applies only to this operation. Ordinary
    // replay still reports that the same cache entry is too old.
    CHECK(!manager.screencap() && error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CAPTURE));
    CHECK(manager.connected() && unit->pulls == 3);

    unit->idle = false;
    unit->next_native_ns = native_now;
    CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_NEW, native_now));
    unit->idle = true;
    CHECK(delivered(manager.screencap(), 2, 2, MAA_WS_SAMPLE_REUSED, native_now));
    CHECK(unit->pulls == 5 && unit->releases == 0);
    return true;
}

bool stale_pending_can_replay_a_different_cached_sample() {
    native_now = native_start + age_limit;
    ManagerFixture<CachedDxgi> fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    unit->next_native_ns = ++native_now;
    // Model a cache refresh independent of Manager's still-staged first frame.
    CHECK(unit->screencap());
    unit->idle = true;
    CHECK(delivered(manager.screencap(), 1, 2, MAA_WS_SAMPLE_REUSED, native_now));
    CHECK(manager.connected() && unit->pulls == 3 && unit->releases == 0);
    return true;
}

bool legacy_public_cache_replays_aged_pending() {
    native_now = native_start + age_limit;
    auto config = options();
    config.policy.max_native_sample_age_ns = 0;
    ManagerFixture<CachedDxgi> fixture(config);
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    ++native_now;
    unit->idle = true;
    CHECK(delivered(manager.screencap(), 1, 1, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start));
    CHECK(delivered(manager.screencap(), 2, 1, MAA_WS_SAMPLE_REUSED, native_start));
    CHECK(unit->pulls == 2 && unit->releases == 0);
    return true;
}
#endif

bool pending_retry_is_bounded() {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    unit->on_unbind = [](CaptureOperation&) { ++native_now; };
    CHECK(!manager.screencap());
    CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CAPTURE));
    CHECK(manager.connected() && unit->pulls == 2);
    unit->on_unbind = {};
    unit->next_native_ns = native_now;
    CHECK(delivered(manager.screencap(), 1, 3, MAA_WS_SAMPLE_NEW, native_now));
    return true;
}

bool rejected_candidate_interruption(bool cancel, bool cleanup, bool throw_unbind) {
    native_now = native_start + age_limit + 1;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    unit->fail_release = cleanup;
    unit->on_unbind = [&](CaptureOperation& op) {
        if (cancel) manager.cancellation_handle()->request();
        else op.deadline_ns = 0;
        if (throw_unbind) throw std::runtime_error("unbind failure");
    };
    CHECK(!manager.connect() && !manager.connected());
    CHECK(error_is(manager, cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED, MAA_WS_STAGE_CONNECT));
    CHECK(unit->pulls == 1 && unit->releases == 1);
    return true;
}

bool rejected_capture_interruption(bool cancel) {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect() && manager.screencap());
    ++native_now;
    unit->on_unbind = [&](CaptureOperation& op) {
        if (cancel) manager.cancellation_handle()->request();
        else op.deadline_ns = 0;
        throw std::runtime_error("unbind after rejection");
    };
    CHECK(!manager.screencap() && !manager.connected());
    CHECK(error_is(manager, cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED, MAA_WS_STAGE_CAPTURE));
    return true;
}

bool new_and_replayed_samples_expire_at_delivery() {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    CHECK(manager.connect());
    CHECK(delivered(manager.screencap(), 1, 1, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start));

    unit->on_unbind = [](CaptureOperation&) { ++native_now; };
    CHECK(!manager.screencap()); // Fresh on entry, age limit + 1 ns on unbind.
    CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CAPTURE));
    CHECK(manager.connected() && unit->pulls == 2 && unit->releases == 0);

    unit->on_unbind = {};
    unit->next_native_ns = native_now;
    const auto fresh = manager.screencap();
    const auto fresh_native_ns = native_start + age_limit + 1;
    CHECK(delivered(fresh, 2, 3, MAA_WS_SAMPLE_NEW, fresh_native_ns));
    native_now = fresh_native_ns + age_limit;
    unit->replay = true;
    const auto replay = manager.screencap();
    CHECK(delivered(replay, 3, 3, MAA_WS_SAMPLE_REUSED, fresh_native_ns));
    CHECK(replay->sample.sampled_at_ns == fresh->sample.sampled_at_ns && replay->sample.session_id == fresh->sample.session_id);

    unit->on_unbind = [](CaptureOperation&) { ++native_now; };
    CHECK(!manager.screencap()); // Replay keeps the original timestamp through unbind.
    CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CAPTURE));
    CHECK(manager.connected() && unit->pulls == 5 && unit->releases == 0);
    CHECK(!manager.cancellation_handle()->request());

    unit->on_unbind = {};
    unit->replay = false;
    unit->next_native_ns = native_now;
    CHECK(delivered(manager.screencap(), 4, 6, MAA_WS_SAMPLE_NEW, fresh_native_ns + age_limit + 1));
    return true;
}

bool interruption_wins_at_unbind() {
    for (bool cancel : {true, false}) {
        native_now = native_start + age_limit;
        ManagerFixture fixture;
        auto& [manager, unit] = fixture;
        const auto signal = manager.cancellation_handle();
        CHECK(manager.connect());
        CHECK(delivered(manager.screencap(), 1, 1, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING, native_start));
        bool requested = false;
        unit->on_unbind = [&](CaptureOperation& operation) {
            ++native_now;
            if (cancel) requested = signal->request();
            else operation.deadline_ns = 0; // Inject an elapsed library deadline; no wall-clock wait.
        };
        CHECK(!manager.screencap());
        CHECK(error_is(manager, cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED, MAA_WS_STAGE_CAPTURE));
        CHECK(requested == cancel && !signal->request());
        CHECK(!manager.connected() && manager.selected_unit_name().empty() && unit->releases == 1);

        unit->on_unbind = {};
        unit->next_native_ns = native_now;
        CHECK(manager.connect());
        CHECK(delivered(manager.screencap(), 2, 3, MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING,
                        native_start + age_limit + 1));
    }
    return true;
}

bool cleanup_preserves_primary_error() {
    native_now = native_start + age_limit;
    ManagerFixture fixture;
    auto& [manager, unit] = fixture;
    unit->on_unbind = [](CaptureOperation&) { ++native_now; };
    unit->fail_release = true;
    CHECK(!manager.connect() && !manager.connected() && manager.selected_unit_name().empty());
    CHECK(unit->pulls == 1 && unit->releases == 1);
    CHECK(error_is(manager, MAA_WS_STALE_FRAME, MAA_WS_STAGE_CONNECT));
    CHECK(!manager.cancellation_handle()->request());

    // The cleanup error must not replace the primary error, but must prevent
    // a retry on a Manager that could still own resources.
    CHECK(!manager.connect() && error_is(manager, MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT, false));
    manager.inactive();
    CHECK(unit->pulls == 1 && unit->releases == 1);
    return true;
}
}

int main(int argc, char** argv) {
    const bool legacy_only = argc == 2 && std::string_view(argv[1]) == "legacy";
    const auto run = [](const char* name, bool (*test)()) {
        try { return test(); }
        catch (const std::exception& error) {
            std::fprintf(stderr, "%s: %s\n", name, error.what());
            return false;
        }
    };
    bool ok = true;
    for (bool cancel : {false, true}) for (bool throwing : {false, true}) {
        ok = legacy_rejected_candidate_keeps_provider_error(cancel, throwing) && ok;
        ok = legacy_capture_provider_error_at_unbind(cancel, throwing) && ok;
    }
    ok = capture_deadline_then_cancel_at_unbind(false) && ok;
    ok = run("legacy aged pending and replay", legacy_capture_delivers_aged_pending_and_replay) && ok;
#ifdef MWS_TEST_SOURCE_RESOLVER
    ok = run("legacy public cache replay", legacy_public_cache_replays_aged_pending) && ok;
#endif
    if (legacy_only) return ok ? 0 : 1;
    ok = capture_deadline_then_cancel_at_unbind(true) && ok;
    ok = run("single candidate", single_candidate_commit) && ok;
    ok = run("multiple candidates", multiple_candidate_commits) && ok;
    ok = run("pending resample", expired_pending_resamples) && ok;
    ok = run("pending unbind", pending_expires_during_unbind) && ok;
    ok = run("pending interruption or timeout", pending_retry_failure) && ok;
#ifdef MWS_TEST_SOURCE_RESOLVER
    for (bool expire_on_unbind : {false, true}) ok = stale_pending_with_public_cache_keeps_timeout(expire_on_unbind) && ok;
    ok = run("pending rejection with different cache sample", stale_pending_can_replay_a_different_cached_sample) && ok;
#endif
    ok = run("bounded retry", pending_retry_is_bounded) && ok;
    for (bool cancel : {false, true}) for (bool cleanup : {false, true})
        for (bool throwing : {false, true}) ok = rejected_candidate_interruption(cancel, cleanup, throwing) && ok;
    for (bool cancel : {false, true}) ok = rejected_capture_interruption(cancel) && ok;
    ok = run("new/replayed delivery", new_and_replayed_samples_expire_at_delivery) && ok;
    ok = run("cancellation/deadline", interruption_wins_at_unbind) && ok;
    ok = run("cleanup primary error", cleanup_preserves_primary_error) && ok;
    return ok ? 0 : 1;
}
