#include "CandidateMethods.hpp"
#include <chrono>
#include <algorithm>
#include "maa-capture/Logger.h"
#if defined(_WIN32)
#include "maa-capture/Windows/DesktopDupScreencap.h"
#include "maa-capture/Windows/DesktopDupWindowScreencap.h"
#include "maa-capture/Windows/GdiScreencap.h"
#include "maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h"
#include "maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h"
#include "maa-capture/Windows/ScreenDCScreencap.h"
#elif defined(__APPLE__)
#include "maa-capture/MacOS/ScreenCaptureKitScreencap.h"
#else
#if MWS_PIPEWIRE_AVAILABLE
#include "maa-capture/Linux/PipeWireScreencap.h"
#endif
#if MWS_WLR_AVAILABLE
#include "maa-capture/Linux/WlrScreencap.h"
#endif
#endif
namespace mws {
ScreencapMethod available_builtin_methods() {
#if defined(_WIN32)
    return Method_GDI | Method_DXGI_DesktopDup | Method_DXGI_DesktopDup_Window | Method_PrintWindow | Method_ScreenDC
#if MWS_FRAMEPOOL_AVAILABLE
        | Method_FramePool
#endif
        ;
#elif defined(__APPLE__)
    return Method_ScreenCaptureKit;
#else
    return 0
#if MWS_PIPEWIRE_AVAILABLE
        | Method_PipeWire
#endif
#if MWS_WLR_AVAILABLE
        | Method_Wlr
#endif
        ;
#endif
}
const char* method_name(uint64_t m) {
    switch (m) {
    case Method_GDI: return "GDI";
    case Method_FramePool: return "FramePool";
    case Method_DXGI_DesktopDup: return "DXGI_DesktopDup";
    case Method_DXGI_DesktopDup_Window: return "DXGI_DesktopDup_Window";
    case Method_PrintWindow: return "PrintWindow";
    case Method_ScreenDC: return "ScreenDC";
    case Method_PipeWire: return "PipeWire";
    case Method_Wlr: return "Wlr";
    case Method_ScreenCaptureKit: return "ScreenCaptureKit";
    default: return "Custom";
    }
}
#if MWS_PIPEWIRE_AVAILABLE
static auto make_pipewire(const CaptureOptions& options) {
    return std::make_shared<PipeWireScreencap>(options.target, bool(options.policy.flags & MAA_WS_POLICY_PIPEWIRE_CACHE));
}
#endif
ScreencapMgr::ScreencapMgr(CaptureOptions options) : options_(std::move(options)) {
    if (!validate_options(options_, error_)) throw std::invalid_argument(error_.message);
#if MWS_PIPEWIRE_AVAILABLE
    if (options_.target.type == MAA_WS_TARGET_PIPEWIRE && options_.target.pipewire_fd >= 0)
        portal_ = make_pipewire(options_);
#endif
}
#if MWS_PIPEWIRE_AVAILABLE
void ScreencapMgr::discard_portal(uint32_t stage, bool has_primary) noexcept {
    if (!portal_) return;
    MaaWSError cleanup {};
    if (!portal_->discard_authorization(stage, cleanup))
        record_cleanup_failure(cleanup, has_primary, "release");
}
#endif
ScreencapMgr::~ScreencapMgr() { try { inactive(); } catch (...) {} }
// PipeWire may renegotiate or lose its source while a candidate is being
// copied or unbound. Recheck the backend token at the commit point.
static bool ready_to_commit(ScreencapBase& unit, const CaptureFrame& frame,
                            const CaptureOperation& operation, MaaWSError& error)
{
#if defined(_WIN32)
    // Window leases and output layouts can both change during unbind.
    // Keep cancellation/deadline priority even if revalidation blocks.
    if (frame.source.target_type == MAA_WS_TARGET_WINDOW || frame.source.target_type == MAA_WS_TARGET_MONITOR) {
        bool valid = false;
        try {
            valid = unit.validate_pending_frame(frame);
            if (!valid) error = unit.last_error();
        } catch (...) {
            error = capture_error(MAA_WS_INTERNAL_ERROR, operation.stage, "Source revalidation threw", frame.source.method);
        }
        if (!operation.check(error,frame.source.method)) return false;
        if (!valid) {
            if (!error.code) error = capture_error(MAA_WS_TARGET_CHANGED,operation.stage,"Source changed before publication",frame.source.method);
            error.stage = operation.stage;
            return false;
        }
        // Even without a QPC limit, the source check can exhaust the library budget.
        if (operation.max_sample_age_ns) return operation.accepts(frame, error);
    }
#endif
    const bool stream = frame.source.method == MAA_WS_METHOD_PIPEWIRE;
    if (!stream && !operation.max_native_sample_age_ns) return true;
    if (stream && !unit.validate_pending_frame(frame)) {
        error = unit.last_error();
        error.stage = operation.stage;
        return false;
    }
    return operation.accepts(frame, error);
}

#ifdef MWS_TEST_NATIVE_AGE_CLOCK
uint64_t test_native_now_ns();
#endif
std::shared_ptr<CaptureOperation> ScreencapMgr::begin_operation(uint32_t stage) {
    auto operation = std::make_shared<CaptureOperation>();
    operation->stage = stage; operation->policy_flags = options_.policy.flags; operation->max_sample_age_ns = options_.policy.max_sample_age_ns;
    operation->max_native_sample_age_ns = options_.policy.max_native_sample_age_ns;
#ifdef MWS_TEST_NATIVE_AGE_CLOCK
    operation->native_now_ns = test_native_now_ns;
#endif
    operation->limit(stage == MAA_WS_STAGE_CONNECT ? options_.policy.connect_timeout_ns : options_.policy.capture_timeout_ns);
    if (stage == MAA_WS_STAGE_CONNECT) operation->limit(options_.policy.first_frame_timeout_ns);
    operation->cancellation = cancellation_; operation_epoch_ += 2;
    if (!operation_epoch_) operation_epoch_ = 2;
    operation->epoch = operation_epoch_; cancellation_->state_.store(operation_epoch_);
    return operation;
}
void ScreencapMgr::end_operation() noexcept {
    cancellation_->state_.store(0);
}
bool ScreencapMgr::record_cleanup_failure(const MaaWSError& error, bool has_primary, const char* action) noexcept {
    // A failed cleanup may leave native state live. Do not implicitly retry it
    // or enter another session with this Manager (even with a different unit).
    cleanup_failed_ = true;
    if (!has_primary) error_ = error;
    // The C interface has one structured error slot. A diagnostic sink must not mask either error.
    try {
        if (g_log_sink) {
            std::ostringstream log;
            log << "event=manager_cleanup_failed action=" << action << " code=" << error.code
                << " stage=" << error.stage << " method=" << error.method << " native=" << error.native_code
                << " domain=" << (valid_text(error.native_domain) ? error.native_domain : "")
                << " primary_preserved=" << has_primary
                << " message=" << (valid_text(error.message) ? error.message : "");
            g_log_sink(LogLevel::Warn, log.str());
        }
    } catch (...) {}
    return false;
}
bool ScreencapMgr::unbind_operation(ScreencapBase& unit, const CaptureOperation& operation, bool has_primary) noexcept {
    try { unit.set_operation(nullptr); return true; }
    catch (...) {
        // Bailout skips the subsequent commit check; observe any interruption
        // that occurred during unbinding before reporting cleanup failure.
        if (!has_primary) has_primary = !operation.check(error_);
        return record_cleanup_failure(
            capture_error(MAA_WS_INTERNAL_ERROR, operation.stage, "Provider operation cleanup threw an exception"),
            has_primary, "unbind");
    }
}
bool ScreencapMgr::release_unit(ScreencapBase& unit, uint32_t stage, bool has_primary) noexcept {
    try {
        if (unit.release_resources()) return true;
        const auto error = unit.last_error();
        return record_cleanup_failure(error.code ? error : capture_error(MAA_WS_INTERNAL_ERROR, stage, "Provider resource cleanup failed"),
                                      has_primary, "release");
    } catch (...) {
        return record_cleanup_failure(capture_error(MAA_WS_INTERNAL_ERROR, stage, "Provider resource cleanup threw an exception"),
                                      has_primary, "release");
    }
}
bool ScreencapMgr::stop_selected(uint32_t stage, bool has_primary) noexcept {
    pending_frame_.reset();
    connected_ = false;
    selected_unit_name_.clear();
    auto unit = std::move(selected_);
    return !unit || release_unit(*unit, stage, has_primary);
}
bool ScreencapMgr::register_unit(std::string key, uint32_t scope, uint32_t valid_fields, std::shared_ptr<ScreencapBase> unit) {
    if (connected_ || cleanup_failed_) return fail(capture_error(MAA_WS_INVALID_STATE, MAA_WS_STAGE_CREATE, "Cannot register on a connected Manager or after failed cleanup"));
    if (options_.target.type != MAA_WS_TARGET_CUSTOM || key != options_.target.source_key || scope != target_scope(options_.target) ||
        !unit || units_.contains(key) || (valid_fields & ~31u))
        return fail(capture_error(MAA_WS_SOURCE_MISMATCH, MAA_WS_STAGE_CREATE, "Provider must match the custom target and declared scope"));
    units_.emplace(std::move(key), std::move(unit)); custom_valid_fields_ = valid_fields; return true;
}
bool ScreencapMgr::validate_custom_frame(CaptureFrame& frame, uint32_t stage) {
    if (options_.target.type != MAA_WS_TARGET_CUSTOM) return true;
    auto& s = frame.source;
    if (frame.image.empty() || frame.image.channels() != 3 || s.struct_size != sizeof(s) || s.target_type != MAA_WS_TARGET_CUSTOM
        || !valid_text(s.source_key) || std::strcmp(s.source_key,options_.target.source_key) || s.scope != target_scope(options_.target)
        || (s.valid_fields & ~31u) || (s.valid_fields & custom_valid_fields_) != custom_valid_fields_)
        return fail(capture_error(MAA_WS_SOURCE_MISMATCH, stage, "Custom frame differs from the declared source"));
    if (!valid_frame_geometry(s,frame.image.cols,frame.image.rows))
        return fail(capture_error(MAA_WS_UNSUPPORTED_GEOMETRY,stage,"Custom frame has invalid geometry"));
    s.method = 0; s.verification = MAA_WS_VERIFY_PROVIDER; s.pixel_semantics = MAA_WS_PIXELS_PROVIDER;
    s.limitations |= MAA_WS_LIMIT_PROVIDER_IDENTITY;
    s.pixel_width = frame.image.cols; s.pixel_height = frame.image.rows;
    // Custom providers cannot certify native sampling or content freshness.
    frame.sample = {sizeof(MaaWSFrameSampleInfo), MAA_WS_SAMPLE_UNKNOWN, 0, 0, 0, 0};
    if (!s.timestamp_ns) s.timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    return true;
}
void ScreencapMgr::build_builtin_units() {
    if (options_.target.type == MAA_WS_TARGET_CUSTOM) return;
    const auto methods = detail::candidate_methods(options_);
    const auto enabled = methods.enabled;
    const auto& t = options_.target;
    const auto add = [&](uint64_t flag, auto create) {
        if (!(methods.authorized & flag) || units_.contains(method_name(flag))) return;
        if (!(enabled & flag)) {
            if (options_.policy.flags & MAA_WS_POLICY_DIAGNOSTICS) {
                const bool no_clock = options_.policy.max_native_sample_age_ns && !(flag & detail::native_age_methods);
                LogDebug << "event=candidate_rejected method=" << flag << " reason=" << (no_clock ? "native_age" : "may_activate");
            }
            return;
        }
        units_[method_name(flag)] = create();
    };
#if defined(_WIN32)
    add(Method_GDI, [&] { return std::make_shared<GdiScreencap>(t); });
    add(Method_FramePool, [&] { return std::make_shared<FramePoolWithPseudoMinimizeScreencap>(t, bool(options_.policy.flags & MAA_WS_POLICY_FRAMEPOOL_CACHE)); });
    add(Method_DXGI_DesktopDup, [&] { return std::make_shared<DesktopDupScreencap>(t,Method_DXGI_DesktopDup,bool(options_.policy.flags & MAA_WS_POLICY_DXGI_CACHE)); });
    add(Method_DXGI_DesktopDup_Window, [&] { return std::make_shared<DesktopDupWindowScreencap>(t,bool(options_.policy.flags & MAA_WS_POLICY_DXGI_CACHE)); });
    add(Method_PrintWindow, [&] { return std::make_shared<PrintWindowWithPseudoMinimizeScreencap>(t); });
    add(Method_ScreenDC, [&] { return std::make_shared<ScreenDCScreencap>(t); });
#elif defined(__APPLE__)
    add(Method_ScreenCaptureKit, [&] { return std::make_shared<ScreenCaptureKitScreencap>(t); });
#else
#if MWS_PIPEWIRE_AVAILABLE
    add(Method_PipeWire, [&] { return portal_ ? portal_ : make_pipewire(options_); });
#endif
#if MWS_WLR_AVAILABLE
    if ((enabled & Method_Wlr) && !units_.contains("Wlr")) {
        auto client = std::make_shared<WaylandClient>();
        if (client->connect(t.socket_name)) units_["Wlr"] = std::make_shared<WlrScreencap>(client, t);
        else fail(capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CONNECT, "Cannot connect to Wayland socket"));
    }
#endif
#endif
}
// An attempt owns only the candidate it enters, from preparation to rollback
// or selection. The selected session is transferred to the Manager at commit.
struct ScreencapMgr::CandidateAttempt {
    static constexpr auto stage = MAA_WS_STAGE_CONNECT;

    ScreencapMgr& manager;
    const std::shared_ptr<ScreencapBase>& unit;
    const CaptureOperation& operation;
    bool binding_attempted = false;
    bool finished = false;

    CandidateAttempt(ScreencapMgr& manager, const std::shared_ptr<ScreencapBase>& unit, const CaptureOperation& operation)
        : manager(manager), unit(unit), operation(operation) {}
    CandidateAttempt(const CandidateAttempt&) = delete;
    CandidateAttempt& operator=(const CandidateAttempt&) = delete;
    ~CandidateAttempt() { rollback(true); }

    bool unbind(bool has_primary) noexcept {
        return !std::exchange(binding_attempted, false) || manager.unbind_operation(*unit, operation, has_primary);
    }

    bool rollback(bool has_primary) noexcept {
        if (std::exchange(finished, true)) return true;
        const bool unbound = unbind(has_primary);
        // A failed unbind already set a primary error if there was none.
        const bool released = manager.release_unit(*unit, stage, has_primary || !unbound);
        return unbound && released;
    }

    void commit(std::string&& name, CaptureFrame&& frame) noexcept {
        manager.selected_ = unit;
        manager.selected_unit_name_ = std::move(name);
        manager.pending_frame_ = std::move(frame);
        manager.connected_ = true;
        finished = true;
    }
};

bool ScreencapMgr::connect() {
    if (cleanup_failed_) return fail(capture_error(MAA_WS_INVALID_STATE, MAA_WS_STAGE_CONNECT, "Provider cleanup failed; destroy and recreate the Manager"));
#if MWS_PIPEWIRE_AVAILABLE
    if (portal_ && !portal_->check_authorization(error_)) {
        stop_selected(MAA_WS_STAGE_CONNECT, true);
        return false;
    }
    // Covers interruption and exceptions before a CandidateAttempt even exists.
    // After transfer there is no descriptor left for this guard to close.
    OnScopeLeave([&] { discard_portal(MAA_WS_STAGE_CONNECT, true); });
#endif
    auto operation = begin_operation(MAA_WS_STAGE_CONNECT); OperationGuard operation_guard {*this};
    const bool interrupted = !operation->check(error_);
    if (!stop_selected(MAA_WS_STAGE_CONNECT, interrupted) || interrupted || !operation->check(error_)) return false;
    build_builtin_units();
    if (units_.empty()) return fail(capture_error(MAA_WS_METHOD_UNAVAILABLE, MAA_WS_STAGE_CONNECT, "No matching capture provider"));
    struct Candidate { std::string name; std::shared_ptr<ScreencapBase> unit; std::chrono::steady_clock::duration duration; };
    std::vector<Candidate> candidates;
    const auto take = [&](const std::string& name, const std::shared_ptr<ScreencapBase>& unit,
                          std::chrono::steady_clock::duration* trial_duration = nullptr) {
        if (!operation->check(error_)) return false;
        CandidateAttempt attempt {*this, unit, *operation};
        auto start = std::chrono::steady_clock::now();
        const auto sample = [&]() -> std::optional<CaptureFrame> {
            unit->enable_diagnostics(bool(options_.policy.flags & MAA_WS_POLICY_DIAGNOSTICS));
            start = std::chrono::steady_clock::now();
            if (!operation->check(error_)) return {};
            attempt.binding_attempted = true; // A throwing hook may have partially bound the operation.
            unit->set_operation(operation);
            if (!operation->check(error_)) return {};
            auto frame = unit->screencap();
            if (!operation->check(error_, frame ? frame->source.method : unit->last_error().method)) return {};
            if (!frame) {
                error_ = unit->last_error();
                if (!error_.code) fail(capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CONNECT, "Candidate did not return a frame"));
                return {};
            }
            if (!validate_custom_frame(*frame, MAA_WS_STAGE_CONNECT)) return {};
            // A retained first frame must own its pixels even for a C++ provider view.
            frame->image = frame->image.clone();
            if (!operation->accepts(*frame, error_)) return {};
            return frame;
        };
        std::optional<CaptureFrame> frame;
        std::string selected_name;
        try {
            frame = sample();
            if (frame && !trial_duration) selected_name = name;
        } catch (...) {
            frame.reset();
            if (operation->check(error_))
                fail(capture_error(MAA_WS_INTERNAL_ERROR, MAA_WS_STAGE_CONNECT, "Candidate preparation or capture threw an exception"));
        }
        if (trial_duration) *trial_duration = std::chrono::steady_clock::now() - start;
        if (!attempt.unbind(!frame)) frame.reset();
        // Strict age checks give an interruption during unbind priority even
        // after rejection. Non-strict callers retain the rejected candidate's error.
        if ((frame || operation->max_native_sample_age_ns) &&
            (!operation->check(error_, frame ? frame->source.method : error_.method) ||
             (frame && !ready_to_commit(*unit, *frame, *operation, error_)))) frame.reset();
        if (frame && !trial_duration) {
            attempt.commit(std::move(selected_name), std::move(*frame));
            return true;
        }
        return attempt.rollback(!frame) && frame.has_value();
    };
    // A single provider keeps its first frame without a trial release and reopen.
    if (units_.size() == 1) {
        auto& [name, unit] = *units_.begin();
        return take(name, unit);
    }
    for (auto& [name, unit] : units_) {
        std::chrono::steady_clock::duration duration {};
        const bool valid = take(name, unit, &duration);
        if (cleanup_failed_ || !operation->check(error_)) return false;
        LogDebug << "candidate=" << name << " sample_ns=" << std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count()
            << " samples=1 phase=cold valid=" << valid << " error=" << (valid ? 0 : error_.code)
            << " stage=" << (valid ? 0 : error_.stage) << " native=" << (valid ? 0 : error_.native_code);
        if (valid) candidates.push_back({name, unit, duration});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.duration < b.duration; });
    for (const auto& candidate : candidates) {
        if (take(candidate.name, candidate.unit)) return true;
        if (cleanup_failed_ || !operation->check(error_)) return false;
    }
    return false;
}
std::optional<CaptureFrame> ScreencapMgr::screencap() {
    if (!connected_ || !selected_) { fail(capture_error(MAA_WS_INVALID_STATE, MAA_WS_STAGE_CAPTURE, "Manager is not connected")); return {}; }
    auto operation = begin_operation(MAA_WS_STAGE_CAPTURE); OperationGuard operation_guard {*this};
    const bool strict_native_age = operation->max_native_sample_age_ns != 0;
    bool operation_interrupted = false;
    const auto check_operation = [&](uint64_t method = 0) {
        operation_interrupted = !operation->check(error_, method);
        return !operation_interrupted;
    };
    const auto take = [&](bool& connection_frame) -> std::optional<CaptureFrame> {
        selected_->set_operation(operation);
        std::optional<CaptureFrame> frame;
        bool pending_layout_changed = false;
        if (pending_frame_) {
            auto pending = std::move(*pending_frame_); pending_frame_.reset();
            MaaWSError freshness {};
            const bool valid = selected_->validate_pending_frame(pending);
            pending_layout_changed = !valid && pending.source.method == MAA_WS_METHOD_PIPEWIRE &&
                                     selected_->last_error().code == MAA_WS_LAYOUT_CHANGED;
            if (valid && operation->accepts(pending, freshness)) {
                connection_frame = true;
                frame = std::move(pending);
            } else if (strict_native_age && freshness.code == MAA_WS_STALE_FRAME) {
                operation->rejected_pending_sample = CaptureOperation::SampleIdentity::of(pending);
            }
        }
        if (!frame) {
            if (!check_operation()) return {};
            frame = selected_->screencap();
        }
        if (!check_operation(frame ? frame->source.method : selected_->last_error().method)) return {};
        if (!frame) {
            error_ = selected_->last_error();
            // Rejecting the pending frame is internal: if resampling only
            // times out, surface that layout change once to the caller.
            if (pending_layout_changed && error_.code == MAA_WS_TIMEOUT)
                error_ = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "Pending PipeWire sample expired", MAA_WS_METHOD_PIPEWIRE);
            if (!error_.code) fail(capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Provider did not return a frame"));
            return {};
        }
        if (!validate_custom_frame(*frame, MAA_WS_STAGE_CAPTURE)) return {};
        if (connection_frame) frame->sample.flags |= MAA_WS_SAMPLE_CONNECT_PENDING;
        if (options_.target.type == MAA_WS_TARGET_CUSTOM) frame->image = frame->image.clone();
        // Strict pending frames already passed the initial check. Validate
        // them again after unbind, where a late rejection can be resampled.
        if (connection_frame && strict_native_age) return frame;
        if (!operation->accepts(*frame, error_)) {
            // This error came from the operation, not from the provider.
            operation_interrupted = error_.code == MAA_WS_CANCELLED || error_.code == MAA_WS_DEADLINE_EXCEEDED;
            return {};
        }
        return frame;
    };
    std::optional<CaptureFrame> frame;
    for (;;) {
        bool connection_frame = false;
        try { frame = take(connection_frame); }
        catch (...) {
            if (operation->check(error_)) fail(capture_error(MAA_WS_INTERNAL_ERROR, MAA_WS_STAGE_CAPTURE, "Provider capture threw an exception"));
            unbind_operation(*selected_, *operation, true);
            stop_selected(MAA_WS_STAGE_CAPTURE, true);
            return {};
        }
        const bool unbound = unbind_operation(*selected_, *operation, !frame);
        const auto method = frame ? frame->source.method : error_.method;
        // Strict age gives a late interruption priority. Non-strict capture short-
        // circuits on failed unbind or an interruption already observed by take().
        const bool interrupted = strict_native_age
            ? !operation->check(error_, method) || operation_interrupted || !unbound
            : !unbound || operation_interrupted || !operation->check(error_, method);
        if (interrupted) {
            stop_selected(MAA_WS_STAGE_CAPTURE, true);
            return {};
        }
        if (!frame) return {};
        MaaWSError rejection {};
        // Non-strict PipeWire publishes its validation error immediately. A
        // strict pending rejection stays local until we decide whether to retry.
        if (ready_to_commit(*selected_, *frame, *operation, strict_native_age ? rejection : error_)) break;
        if (!operation->check(error_, method)) {
            stop_selected(MAA_WS_STAGE_CAPTURE, true);
            return {};
        }
        if (!strict_native_age) return {};
        if (!connection_frame || rejection.code != MAA_WS_STALE_FRAME) {
            fail(rejection);
            return {};
        }
        // take() consumed pending_frame_. Retry once under the same operation,
        // excluding the rejected sample from timeout replay.
        operation->rejected_pending_sample = CaptureOperation::SampleIdentity::of(*frame);
        frame.reset();
    }
    frame->source.frame_id = ++next_frame_;
    frame->sample.delivered_at_ns = capture_clock_ns();
    if ((options_.policy.flags & MAA_WS_POLICY_DIAGNOSTICS) && (next_frame_ <= 4 || !(next_frame_ & (next_frame_ - 1))))
        LogDebug << "event=frame_delivered method=" << frame->source.method << " elapsed_ns=" << capture_clock_ns()-operation->started_ns
            << " sample=" << frame->sample.sample_id << " flags=" << frame->sample.flags << " delivery=" << next_frame_;
    return frame;
}
void ScreencapMgr::inactive() {
    stop_selected(MAA_WS_STAGE_CAPTURE, false);
#if MWS_PIPEWIRE_AVAILABLE
    discard_portal(MAA_WS_STAGE_CAPTURE, cleanup_failed_);
#endif
}
}
