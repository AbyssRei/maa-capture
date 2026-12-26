#include "CaptureInternal.hpp"
#include <chrono>
#include <cstring>
#include "maa-capture/Logger.h"
#if defined(_WIN32)
#include "maa-capture/Windows/SafeWindows.hpp"
#include "maa-capture/Windows/PseudoMinimizeHelper.h"
#endif
#ifdef MWS_TEST_REPLAY_BOUNDARY
namespace mws { void test_after_replay_clone(CaptureOperation&); void test_after_new_clone(CaptureOperation&); }
#endif
namespace mws::detail {
// The standalone sample-clock regression links its own deterministic resolver.
#if !defined(__APPLE__) && !defined(MWS_TEST_SOURCE_RESOLVER)
bool resolve_source(const CaptureTarget& t, MaaWSFrameInfo& i, uint64_t& identity, MaaWSError& e) {
    i = {}; i.struct_size = sizeof(i); i.target_type = t.type; i.scope = target_scope(t);
    i.axis = MAA_WS_AXIS_X_RIGHT_Y_DOWN; i.limitations = MAA_WS_LIMIT_NONATOMIC;
    if (t.type == MAA_WS_TARGET_PIPEWIRE || t.type == MAA_WS_TARGET_WLR) {
        i.coordinate_unit = MAA_WS_UNIT_PROVIDER; i.coordinate_space = MAA_WS_SPACE_SOURCE;
        i.pixel_semantics = MAA_WS_PIXELS_PROVIDER; i.verification = MAA_WS_VERIFY_PROVIDER;
        i.limitations |= MAA_WS_LIMIT_PROVIDER_IDENTITY;
        copy_text(i.source_key, t.type == MAA_WS_TARGET_WLR ? "wlr:session:" + std::string(t.socket_name) + ":" + std::to_string(t.output_index) : "pipewire:node:" + std::to_string(t.node_id));
        return true;
    }
#if defined(_WIN32)
    auto snapshot = MonitorSnapshot::create(e); if (!snapshot) return false;
    i.layout_before = snapshot->layout_token;
    i.coordinate_unit = MAA_WS_UNIT_PHYSICAL_PIXEL; i.coordinate_space = MAA_WS_SPACE_DESKTOP;
    i.pixel_semantics = MAA_WS_PIXELS_NATIVE; i.verification = MAA_WS_VERIFY_SAMPLED;
    if (t.type == MAA_WS_TARGET_MONITOR) {
        const MaaWSMonitorInfo* found = nullptr;
        for (const auto& m : snapshot->items) if (std::strcmp(m.monitor_key, t.source_key) == 0) {
            if (found || m.identity_scope == MAA_WS_IDENTITY_AMBIGUOUS) { e = capture_error(MAA_WS_TARGET_AMBIGUOUS, MAA_WS_STAGE_CAPTURE, "Monitor key does not identify a unique output"); return false; }
            found = &m;
        }
        if (!found) { e = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "Monitor key is absent"); return false; }
        i.native_id = found->native_id; i.desktop_rect = found->desktop_rect; i.pixel_width = found->pixel_width; i.pixel_height = found->pixel_height;
        // Frame scale maps desktop units to image pixels, not the UI scaling preference.
        i.scale_x = i.scale_y = 1; i.rotation = found->rotation; i.valid_fields = found->valid_fields;
        i.monitor = *found; i.valid_fields |= MAA_WS_VALID_MONITOR;
        copy_text(i.source_key, found->monitor_key); return true;
    }
    HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(t.window_id));
    DWORD pid = 0;
    if (!IsWindow(hwnd) || !GetWindowThreadProcessId(hwnd, &pid)) { e = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "Window no longer exists"); return false; }
    if (t.process_id && t.process_id != pid) { e = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "Window process differs from requested process"); return false; }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    FILETIME created {}, exited {}, kernel {}, user {};
    if (!process || !GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        const auto code = GetLastError(); if (process) CloseHandle(process);
        e = capture_error(code == ERROR_ACCESS_DENIED ? MAA_WS_PERMISSION_DENIED : MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Cannot verify window process", 0, code, "Win32"); return false;
    }
    CloseHandle(process);
    uint64_t value = (uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    if (identity && identity != value) { e = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "Window process was replaced"); return false; }
    identity = value;
    RECT r {}; POINT origin {};
    if (!GetClientRect(hwnd, &r) || !ClientToScreen(hwnd, &origin) || r.right <= 0 || r.bottom <= 0) {
        e = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Window has no capturable client geometry", 0, GetLastError(), "Win32"); return false;
    }
    i.native_id = t.window_id; i.process_id = pid;
    i.desktop_rect = { double(origin.x), double(origin.y), double(r.right), double(r.bottom) };
    i.pixel_width = r.right; i.pixel_height = r.bottom; i.scale_x = i.scale_y = 1;
    i.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY | MAA_WS_VALID_SCALE;
    HMONITOR reference = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL);
    for (const auto& m : snapshot->items) if (m.native_id == reinterpret_cast<uintptr_t>(reference)) {
        if (m.identity_scope != MAA_WS_IDENTITY_AMBIGUOUS) { i.monitor = m; i.valid_fields |= MAA_WS_VALID_MONITOR; }
        break;
    }
    copy_text(i.source_key, "win32:window:" + std::to_string(t.window_id) + ":" + std::to_string(pid) + ":" + std::to_string(identity)); return true;
#else
    e = capture_error(MAA_WS_UNSUPPORTED_OPTION, MAA_WS_STAGE_CAPTURE, "Unsupported source on this platform"); return false;
#endif
}
#endif
}
namespace mws {
void TargetScreencapBase::invalidate_cache(const char* reason) {
    if (cached_frame_ && diagnostics_) {
        const auto count = ++invalidation_count_;
        if (count <= 4 || !(count & (count - 1))) LogDebug << "event=cache_invalidated method=" << method_ << " reason=" << reason << " count=" << count;
    }
    cached_frame_.reset();
}
void TargetScreencapBase::invalidate_session() { invalidate_cache("session"); ++capture_session_; }
bool TargetScreencapBase::validate_window_lifetime() {
#if defined(_WIN32)
    if (target_.type == MAA_WS_TARGET_WINDOW) {
        if (!window_lifetime_) window_lifetime_ = std::make_shared<PseudoMinimizeHelper>(reinterpret_cast<HWND>(static_cast<uintptr_t>(target_.window_id)));
        if (!window_lifetime_->validate_window()) { error_ = window_lifetime_->last_error(); error_.method = method_; invalidate_cache("identity"); return false; }
    }
#endif
    return true;
}
bool TargetScreencapBase::validate_pending_frame(const CaptureFrame& frame) {
    std::lock_guard lock(capture_mutex_);
    if (!validate_window_lifetime()) return false;
    if (frame.sample.session_id && frame.sample.session_id != capture_session_) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "Capture session changed before delivery", method_); return false;
    }
#if defined(_WIN32)
    auto old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct Restore { DPI_AWARENESS_CONTEXT old; ~Restore() { if (old) SetThreadDpiAwarenessContext(old); } } restore { old };
    if (!old) { error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Cannot validate physical geometry", method_, GetLastError(), "Win32"); return false; }
#ifndef MWS_TEST_NO_HWND
    if (target_.type == MAA_WS_TARGET_WINDOW && IsIconic(reinterpret_cast<HWND>(static_cast<uintptr_t>(target_.window_id)))) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "Window minimized before frame publication", method_); return false;
    }
#endif
#endif
    MaaWSFrameInfo current {};
    if (!detail::resolve_source(target_, current, process_identity_, error_)) { error_.method = method_; return false; }
    // Provider session descriptors cannot independently resolve image geometry.
    // Retain their explicitly limited provider identity instead of comparing
    // unknown (zero) dimensions to the first sample and discarding it.
    if (target_.type == MAA_WS_TARGET_PIPEWIRE || target_.type == MAA_WS_TARGET_WLR) {
        if (current.target_type == frame.source.target_type && current.scope == frame.source.scope && !std::strcmp(current.source_key, frame.source.source_key)) return true;
        error_ = capture_error(MAA_WS_SOURCE_MISMATCH, MAA_WS_STAGE_CAPTURE, "Provider session changed before first-frame delivery", method_); return false;
    }
    if (!detail::same_source(frame.source, current, error_)) {
        error_.method = method_; return false;
    }
    return true;
}
bool TargetScreencapBase::validate_source() {
    std::lock_guard lock(capture_mutex_);
    if (!validate_window_lifetime()) return false;
#if defined(_WIN32)
    auto old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct Restore { DPI_AWARENESS_CONTEXT old; ~Restore() { if (old) SetThreadDpiAwarenessContext(old); } } restore { old };
    if (!old) { error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Cannot enter physical pixel DPI context", method_, GetLastError(), "Win32"); return false; }
#endif
    const bool valid = detail::resolve_source(target_, source_, process_identity_, error_);
#if defined(_WIN32)
    // Preflight may precede pseudo-minimize restoration. Process identity was
    // already checked before the geometry query; capture itself still requires
    // fully restored, verified client geometry.
    if (!valid && error_.code == MAA_WS_UNSUPPORTED_GEOMETRY && target_.type == MAA_WS_TARGET_WINDOW
        && IsIconic(reinterpret_cast<HWND>(static_cast<uintptr_t>(target_.window_id)))) return true;
#endif
    return valid;
}
std::optional<CaptureFrame> TargetScreencapBase::screencap() {
    return sample_frame(false);
}
std::optional<CaptureFrame> TargetScreencapBase::sample_frame(bool defer_id) {
    std::lock_guard lock(capture_mutex_);
#if defined(_WIN32)
    auto old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct Restore { DPI_AWARENESS_CONTEXT old; ~Restore() { if (old) SetThreadDpiAwarenessContext(old); } } restore { old };
    if (!old) { error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Cannot enter physical pixel DPI context", method_, GetLastError(), "Win32"); return {}; }
#endif
    error_ = capture_error(MAA_WS_OK, 0, "");
    if (operation_ && !operation_->check(error_,method_)) return {};
    if (!validate_window_lifetime()) return {};
#if defined(_WIN32)
    if (method_ == MAA_WS_METHOD_GDI && PseudoMinimizeHelper::logically_minimized(reinterpret_cast<HWND>(static_cast<uintptr_t>(target_.window_id)))) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "GDI cannot capture a logically minimized window", method_); return {};
    }
#endif
    if (!detail::resolve_source(target_, source_, process_identity_, error_)) { invalidate_cache("source"); error_.method = method_; return {}; }
    const auto before = source_;
    // PipeWire resolves a static node descriptor (no pixel geometry). Its
    // negotiated generation, not a comparison with 0x0, validates the sample.
    const bool stream = method_ == MAA_WS_METHOD_PIPEWIRE;
    const auto invalidate_publication = [&] {
        invalidate_cache(stream ? "stream" : (error_.code == MAA_WS_STALE_FRAME ? "freshness" : "interrupted"));
    };
    const auto verify_publication = [&](const CaptureFrame& candidate) {
        // Cloning the replay or the cache copy can exhaust a strict age budget.
#if defined(_WIN32)
        // Both cache insertion and replay deep-copy pixels after the last source check.
        if (target_.type == MAA_WS_TARGET_WINDOW || cache_timeout_) {
            // New frames still belong to the backend's publication transaction:
            // FramePool must handle Closed and tear down its worker resources there.
            const bool valid = (candidate.sample.flags & MAA_WS_SAMPLE_REUSED) ? validate_pending_frame(candidate)
                : cache_timeout_ ? TargetScreencapBase::validate_pending_frame(candidate) : validate_window_lifetime();
            if (operation_ && !operation_->check(error_, method_)) return false;
            if (!valid) return false;
            if (operation_ && operation_->max_sample_age_ns) return operation_->accepts(candidate, error_);
        }
#endif
        if (!stream) return !operation_ || !operation_->max_native_sample_age_ns || operation_->accepts(candidate, error_);
        const bool valid = validate_pending_frame(candidate);
        // Revalidation may block on the media loop. Termination takes priority,
        // even if the source also became invalid while acquiring that lock.
        if (operation_ && !operation_->check(error_, method_)) return false;
        return valid && (!operation_ || operation_->accepts(candidate, error_));
    };
    if (cached_frame_ && !stream) {
        MaaWSError mismatch {};
        if (!detail::same_source(cached_frame_->source, before, mismatch)) invalidate_cache("layout");
    }
    if (method_ == MAA_WS_METHOD_SCREENDC || method_ == MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW) {
        const auto& w = source_.desktop_rect;
        const auto& r = source_.monitor.desktop_rect;
        if (!(source_.valid_fields & MAA_WS_VALID_MONITOR) || w.x < r.x || w.y < r.y || w.x+w.width > r.x+r.width || w.y+w.height > r.y+r.height) {
            invalidate_cache("visible_geometry");
            error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Visible window capture requires one unambiguous containing output", method_); return {};
        }
        source_.limitations |= MAA_WS_LIMIT_VISIBLE_DESKTOP;
    }
    // Forget metadata from earlier attempts even if a backend does not report it.
    native_sampled_at_ns_ = 0;
    protected_content_status_ = MAA_WS_PROTECTED_CONTENT_UNKNOWN;
    // Keep the library clock independent of the optional native sample time.
    const auto sampled_at_ns = capture_clock_ns();
    auto image = capture_image();
    if (operation_ && !operation_->check(error_,method_)) { invalidate_cache("interrupted"); return {}; }
    if (!image || image->empty()) {
        if (!error_.code) error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Native backend failed to capture", method_);
        if (cache_timeout_ && error_.code == MAA_WS_TIMEOUT && cached_frame_ && cached_frame_->sample.session_id == capture_session_ &&
            (!operation_ || operation_->rejected_pending_sample != CaptureOperation::SampleIdentity::of(*cached_frame_))) {
            const auto timeout = error_;
            auto replay = *cached_frame_; replay.sample.flags = MAA_WS_SAMPLE_REUSED;
            MaaWSFrameInfo after {};
            if (validate_pending_frame(*cached_frame_) && detail::resolve_source(target_, after, process_identity_, error_)
                && detail::same_source(before, after, error_) && (stream || detail::same_source(cached_frame_->source, after, error_))
                && validate_pending_frame(*cached_frame_) && (!operation_ || operation_->accepts(replay,error_))) {
                replay.image = replay.image.clone();
#ifdef MWS_TEST_REPLAY_BOUNDARY
                if (operation_) mws::test_after_replay_clone(*operation_);
#endif
                if (!verify_publication(replay)) { invalidate_publication(); return {}; }
                if (diagnostics_) {
                    const auto count = ++replay_count_;
                    if (count <= 4 || !(count & (count - 1))) LogDebug << "event=cache_replay method=" << method_ << " sample=" << replay.sample.sample_id
                        << " session=" << replay.sample.session_id << " age_ns=" << capture_clock_ns()-replay.sample.sampled_at_ns << " count=" << count;
                }
                error_ = capture_error(MAA_WS_OK, 0, ""); return replay;
            }
            if (!error_.code) error_ = timeout;
        }
        if (error_.code != MAA_WS_TIMEOUT && error_.code != MAA_WS_STALE_FRAME) invalidate_cache("backend_error");
        return {};
    }
    MaaWSFrameInfo after {};
    if (!detail::resolve_source(target_, after, process_identity_, error_) || !detail::same_source(before, after, error_)) { invalidate_cache("publication_source"); error_.method = method_; return {}; }
    if (source_.pixel_semantics == MAA_WS_PIXELS_NATIVE && (uint32_t(image->cols) != source_.pixel_width || uint32_t(image->rows) != source_.pixel_height)) {
        invalidate_cache("buffer_geometry"); error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "Buffer dimensions differ from native content geometry", method_); return {};
    }
    source_.layout_after = after.layout_before; source_.method = method_;
    if (target_.type == MAA_WS_TARGET_WINDOW && method_ != MAA_WS_METHOD_SCREENDC && method_ != MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW) {
        source_.monitor = {}; source_.valid_fields &= ~MAA_WS_VALID_MONITOR;
    }
    source_.pixel_width = image->cols; source_.pixel_height = image->rows;
    source_.content_rect = { 0, 0, double(image->cols), double(image->rows) };
    source_.timestamp_ns = sampled_at_ns;
    CaptureFrame frame { std::move(*image), source_ };
    const auto sample_id = defer_id ? next_sample_ + 1 : ++next_sample_;
    frame.sample = {sizeof(MaaWSFrameSampleInfo), MAA_WS_SAMPLE_NEW, sample_id, source_.timestamp_ns, 0, capture_session_,
                    native_sampled_at_ns_, native_sampled_at_ns_ ? MAA_WS_NATIVE_CLOCK_WINDOWS_QPC : MAA_WS_NATIVE_CLOCK_UNKNOWN, 0,
                    protected_content_status_, 0};
    if (operation_ && !operation_->accepts(frame,error_)) return {};
    // A stream can renegotiate after capture_image releases its loop lock.
    // Check after any copy, even when no replay cache was requested.
    std::optional<CaptureFrame> copy;
    if (cache_timeout_) {
        copy = frame;
        copy->image = frame.image.clone();
#ifdef MWS_TEST_REPLAY_BOUNDARY
        if (operation_) mws::test_after_new_clone(*operation_);
#endif
    }
    if (!verify_publication(frame)) { invalidate_publication(); return {}; }
    if (copy) cached_frame_ = std::move(copy);
    return frame;
}
}
