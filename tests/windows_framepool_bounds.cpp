// Headless FramePool crop/publication regression: no HWND or display API is used.
#ifndef MWS_FRAMEPOOL_AVAILABLE
#define MWS_FRAMEPOOL_AVAILABLE 1
#endif
#define MWS_TEST_REPLAY_BOUNDARY
#include "maa-capture/Windows/SafeWindows.hpp"
#include "windows_cancel_fixture.hpp"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <thread>

namespace winrt { struct hresult_error {}; }

namespace mws {
namespace detail { uint64_t qpc_now_ns() noexcept { return 200; } }
static void (*after_new_clone)(CaptureOperation&) = nullptr;
static void (*after_replay_clone)(CaptureOperation&) = nullptr;
void test_after_new_clone(CaptureOperation& op) { if (after_new_clone) after_new_clone(op); }
void test_after_replay_clone(CaptureOperation& op) { if (after_replay_clone) after_replay_clone(op); }
}

namespace {
using mws::CaptureFrame;
using mws::CaptureOperation;
using mws::CaptureTarget;
using mws::Image;
using mws::capture_error;

struct Fixture {
    RECT physical_bounds {150, 300, 162, 312};
    LONG invisible_border = 0;
    bool dwm_works = true, rect_fails = false;
    bool change_before_window_rect = false, lose_dwm_before_confirmation = false;
    void (*on_dwm)() = nullptr;
    unsigned fallback_calls = 0, pmv2_requests = 0, fail_on_pmv2_request = 0;
    DPI_AWARENESS_CONTEXT fallback_context = nullptr;
    DPI_AWARENESS_CONTEXT source_context = nullptr;
} fixture;
thread_local auto dpi_context = DPI_AWARENESS_CONTEXT_UNAWARE;
thread_local DWORD native_error = ERROR_SUCCESS;

DPI_AWARENESS_CONTEXT set_dpi(DPI_AWARENESS_CONTEXT requested) {
    if (requested == DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 &&
        ++fixture.pmv2_requests == fixture.fail_on_pmv2_request) {
        native_error = ERROR_ACCESS_DENIED;
        return nullptr;
    }
    // Last error need not survive a successful restore call.
    native_error = ERROR_BUSY;
    return std::exchange(dpi_context, requested);
}
HRESULT dwm_bounds(HWND, DWORD, void* result, DWORD) {
    if (const auto cb = std::exchange(fixture.on_dwm, nullptr)) cb();
    if (!fixture.dwm_works) return E_FAIL;
    *static_cast<RECT*>(result) = fixture.physical_bounds;
    return S_OK;
}
BOOL window_rect(HWND, RECT* result) {
    ++fixture.fallback_calls;
    fixture.fallback_context = dpi_context;
    if (fixture.rect_fails) {
        native_error = ERROR_INVALID_WINDOW_HANDLE;
        return FALSE;
    }
    if (std::exchange(fixture.change_before_window_rect, false)) --fixture.physical_bounds.left;
    if (std::exchange(fixture.lose_dwm_before_confirmation, false)) fixture.dwm_works = false;
    // The same native rectangle is virtualized according to the calling thread.
    auto b = fixture.physical_bounds;
    b.left -= fixture.invisible_border;
    b.right += fixture.invisible_border;
    if (dpi_context == DPI_AWARENESS_CONTEXT_UNAWARE) *result = {b.left * 2 / 3, b.top * 2 / 3, b.right * 2 / 3, b.bottom * 2 / 3};
    else if (dpi_context == DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) *result = {b.left * 5 / 6, b.top * 5 / 6, b.right * 5 / 6, b.bottom * 5 / 6};
    else *result = b;
    return TRUE;
}
BOOL equal_rect(const RECT* a, const RECT* b) {
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
BOOL get_client_rect(HWND, RECT* result) { *result = {0, 0, 8, 6}; return TRUE; }
BOOL client_to_screen(HWND, POINT* result) { *result = {152, 303}; return TRUE; }
BOOL not_iconic(HWND) { return FALSE; }
void set_native_error(DWORD error) { native_error = error; }
DWORD get_native_error() { return native_error; }

namespace detail {
bool resolve_source(const CaptureTarget&, MaaWSFrameInfo& source, uint64_t&, MaaWSError&) {
    fixture.source_context = dpi_context;
    source.pixel_width = 8;
    source.pixel_height = 6;
    return true;
}
bool same_source(const MaaWSFrameInfo& a, const MaaWSFrameInfo& b, MaaWSError& error) {
    if (a.pixel_width == b.pixel_width && a.pixel_height == b.pixel_height) return true;
    error = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "Synthetic client area changed");
    return false;
}
}

struct TargetScreencapBase {
    virtual bool validate_pending_frame(const CaptureFrame&);
    bool validate_window_lifetime() const { return true; }
    std::recursive_mutex capture_mutex_;
    const CaptureTarget target_ = CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS);
    const uint64_t method_ = MAA_WS_METHOD_FRAMEPOOL;
    uint64_t capture_session_ = 1, process_identity_ = 0, next_sample_ = 0;
    uint64_t native_sampled_at_ns_ = 0, replay_count_ = 0;
    MaaWSFrameInfo source_ {};
    MaaWSError error_ {};
    uint32_t protected_content_status_ = MAA_WS_PROTECTED_CONTENT_UNKNOWN;
    bool cache_timeout_ = true, diagnostics_ = false;
    std::shared_ptr<mws::CaptureOperation> operation_;
    std::optional<CaptureFrame> cached_frame_;
    std::optional<CaptureFrame> sample_frame(bool defer_id);
    virtual std::optional<Image> capture_image() = 0;
    void invalidate_cache(const char*) { cached_frame_.reset(); }
};
struct ProbeMinimizeHelper { static bool logically_minimized(HWND) { return false; } };
struct FramePoolScreencap : TargetScreencapBase {
    bool validate_pending_frame(const CaptureFrame&) override;
    bool report_closed_item();
    std::optional<CaptureFrame> screencap();
    std::optional<Image> crop(const Image&, int64_t, uint64_t);
    const HWND hwnd_ = reinterpret_cast<HWND>(1); // sentinel, not an OS handle
    std::shared_ptr<std::atomic_bool> source_closed_ = std::make_shared<std::atomic_bool>(false);
    bool source_closed_requires_reconnect_ = false;
    MaaWSError foreground_error_ {};
    bool idle_refresh_ = false;
    bool capturing_sample_ = true;
    uint64_t (*strict_native_now_ns_)() = nullptr;
    int64_t native_sample_time_ = 0;
    int64_t next_native_time = 1;
    bool cap_item_ = true, timeout = false;
    unsigned teardowns = 0;
    struct Worker {
        FramePoolScreencap& owner;
        bool fail_signal = false;
        explicit Worker(FramePoolScreencap& capture) : owner(capture) {}
        template<class Fn> void invoke(Fn action) {
            if (fail_signal) throw winrt::hresult_error{};
            action();
        }
        ~Worker() { if (owner.cap_item_) owner.uninit(); }
    };
    std::unique_ptr<Worker> worker_ = std::make_unique<Worker>(*this);
    void uninit() {
        ++teardowns;
        cap_item_ = false;
        ++capture_session_;
        invalidate_cache("session");
        native_sample_time_ = 0;
        source_closed_.reset();
    }
    void inactive() {
        if (worker_) worker_->invoke([this]() -> std::optional<Image> { uninit(); return {}; });
        worker_.reset();
        source_closed_requires_reconnect_ = false;
        source_closed_.reset();
        invalidate_cache("session");
        ++capture_session_;
    }
    std::optional<Image> capture_image() override {
        if (teardowns && report_closed_item()) {
            source_closed_.reset();
            return {};
        }
        if (timeout) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "Synthetic timeout", method_);
            return {};
        }
        Image raw(12, 12, 4);
        raw.set_to({static_cast<uint8_t>(next_native_time), 22, 33});
        return crop(raw, next_native_time, next_native_time * 100);
    }
};

// These fixtures do not turn on production cache/replay diagnostics.
struct DiscardLog { template<class T> DiscardLog& operator<<(const T&) { return *this; } };
using mws::capture_clock_ns;
using mws::bgra_to_bgr;
#define LogDebug DiscardLog{}
#define PseudoMinimizeHelper ProbeMinimizeHelper

#define SetThreadDpiAwarenessContext set_dpi
#define DwmGetWindowAttribute dwm_bounds
#define GetWindowRect window_rect
#define EqualRect equal_rect
#define GetClientRect get_client_rect
#define ClientToScreen client_to_screen
#define IsIconic not_iconic
#define SetLastError set_native_error
#define GetLastError get_native_error
#include "framepool_bounds_extracted.inc"
#undef GetLastError
#undef SetLastError
#undef IsIconic
#undef ClientToScreen
#undef GetClientRect
#undef EqualRect
#undef GetWindowRect
#undef DwmGetWindowAttribute
#undef SetThreadDpiAwarenessContext
#undef PseudoMinimizeHelper
#undef LogDebug

enum class Publication { unchanged, changed, window_rect_fails, dpi_switch_fails };

bool check(const char* name, DPI_AWARENESS_CONTEXT caller, bool dwm_works,
           Publication publication = Publication::unchanged) {
    fixture = {};
    fixture.dwm_works = dwm_works;
    FramePoolScreencap capture;
    CaptureFrame frame;
    frame.sample.session_id = 1;
    frame.source.pixel_width = 8;
    frame.source.pixel_height = 6;
    std::thread worker([&] {
        set_dpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Image raw(12, 12, 4);
        raw.set_to({11, 22, 33});
        auto cropped = capture.crop(raw, 1, 100);
        if (cropped) frame.image = std::move(*cropped);
    });
    worker.join();
    if (frame.image.cols != 8 || frame.image.rows != 6 ||
        (!dwm_works && fixture.fallback_context != DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        std::fprintf(stderr, "%s: worker crop failed: %s\n", name, capture.error_.message);
        return false;
    }

    set_dpi(caller);
    const auto requests_before = fixture.pmv2_requests;
    uint32_t expected_code = MAA_WS_OK;
    DWORD expected_native = ERROR_SUCCESS;
    const char* expected_message = "";
    switch (publication) {
    case Publication::unchanged: break;
    case Publication::changed:
        // Change only the frame border so the base client-area check still passes.
        ++fixture.physical_bounds.right;
        expected_code = MAA_WS_LAYOUT_CHANGED;
        expected_message = "crop changed before publication";
        break;
    case Publication::window_rect_fails:
        fixture.rect_fails = true;
        expected_code = MAA_WS_CAPTURE_FAILED;
        expected_native = ERROR_INVALID_WINDOW_HANDLE;
        expected_message = "GetWindowRect";
        break;
    case Publication::dpi_switch_fails:
        // The base check succeeds; only the next PMv2 request is denied.
        fixture.fail_on_pmv2_request = requests_before + 2;
        if (!dwm_works) {
            expected_code = MAA_WS_CAPTURE_FAILED;
            expected_native = ERROR_ACCESS_DENIED;
            expected_message = "SetThreadDpiAwarenessContext";
        }
        break;
    }
    const bool valid = capture.validate_pending_frame(frame);
    const bool restored = dpi_context == caller;
    const bool physical_source = fixture.source_context == DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;
    const unsigned expected_fallbacks = dwm_works || publication == Publication::dpi_switch_fails ? 1u : 2u;
    const bool physical_query = fixture.fallback_calls == expected_fallbacks &&
        fixture.fallback_context == DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2;
    const bool no_extra_dpi_switch = !dwm_works ||
        fixture.pmv2_requests == requests_before + (caller == DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ? 2u : 1u);
    const auto& error = capture.foreground_error_;
    const bool expected = valid == (expected_code == MAA_WS_OK) && error.code == expected_code &&
        error.native_code == expected_native && std::strstr(error.message, expected_message) &&
        (!expected_native || std::strcmp(error.native_domain, "Win32") == 0);
    if (!expected || !restored || !physical_source || !physical_query || !no_extra_dpi_switch) {
        std::fprintf(stderr, "%s: valid=%d caller_restored=%d physical_source=%d physical_bounds=%d extra_dpi_switch=%d code=%u native=%lld (%s)\n",
            name, valid, restored, physical_source, physical_query, !no_extra_dpi_switch,
            error.code, static_cast<long long>(error.native_code), error.message);
        return false;
    }
    if (expected_native) {
        fixture.rect_fails = false;
        fixture.fail_on_pmv2_request = 0;
        if (!capture.validate_pending_frame(frame) || dpi_context != caller) {
            std::fprintf(stderr, "%s: unchanged frame did not pass after fallback recovered\n", name);
            return false;
        }
    }
    return true;
}

CaptureFrame take_sample(FramePoolScreencap& capture, uint64_t id) {
    CaptureFrame frame;
    frame.sample.session_id = capture.capture_session_;
    frame.sample.sample_id = id;
    frame.sample.sampled_at_ns = id * 10;
    frame.sample.native_sampled_at_ns = id * 100;
    frame.source.method = MAA_WS_METHOD_FRAMEPOOL;
    frame.source.pixel_width = 8;
    frame.source.pixel_height = 6;
    const auto previous = set_dpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Image raw(12, 12, 4);
    raw.set_to({static_cast<uint8_t>(id), 22, 33});
    if (auto cropped = capture.crop(raw, id, id * 100)) frame.image = std::move(*cropped);
    set_dpi(previous);
    return frame;
}

bool check_delivery(FramePoolScreencap& capture, const CaptureFrame& frame, const char* name, uint32_t expected_code) {
    if (frame.image.empty()) {
        std::fprintf(stderr, "%s: could not stage sample\n", name);
        return false;
    }
    const bool valid = capture.validate_pending_frame(frame);
    if (expected_code == MAA_WS_OK ? valid : !valid && capture.foreground_error_.code == expected_code) return true;
    std::fprintf(stderr, "%s: valid=%d code=%u, expected code=%u (%s)\n",
        name, valid, capture.foreground_error_.code, expected_code, capture.foreground_error_.message);
    return false;
}

bool check_refresh(bool changed) {
    fixture = {};
    FramePoolScreencap capture;
    // Model Manager's retained frame and its actual deep-copy boundary.
    auto pending = take_sample(capture, 1);
    pending.image = pending.image.clone();
    if (changed) --fixture.physical_bounds.left; // Shift the crop by one pixel, not the client area.
    capture.idle_refresh_ = true;
    const auto refreshed = take_sample(capture, 2);
    capture.idle_refresh_ = false;
    bool ok = check_delivery(capture, pending, changed ? "old pending after changed refresh" : "old pending after unchanged refresh",
                             changed ? MAA_WS_LAYOUT_CHANGED : MAA_WS_OK);
    ok &= check_delivery(capture, refreshed, "latest refresh", MAA_WS_OK);
    return ok;
}

bool check_bounds_source_switch(bool dwm_at_crop, bool changed) {
    fixture = {};
    fixture.dwm_works = dwm_at_crop;
    fixture.invisible_border = 1;
    FramePoolScreencap capture;
    auto pending = take_sample(capture, 1);
    pending.image = pending.image.clone();
    fixture.dwm_works = !dwm_at_crop;
    if (changed) ++fixture.physical_bounds.right;
    return check_delivery(capture, pending, dwm_at_crop ? "DWM to GetWindowRect with invisible border" :
                          "GetWindowRect to DWM with invisible border", changed ? MAA_WS_LAYOUT_CHANGED : MAA_WS_OK);
}

bool check_missing_secondary_bounds() {
    fixture = {};
    fixture.rect_fails = true;
    FramePoolScreencap capture;
    auto pending = take_sample(capture, 1);
    pending.image = pending.image.clone();
    bool ok = check_delivery(capture, pending, "DWM available, no fallback baseline", MAA_WS_OK);
    fixture.dwm_works = false;
    fixture.rect_fails = false;
    ok &= check_delivery(capture, pending, "no comparable bounds after DWM loss", MAA_WS_CAPTURE_FAILED);
    return ok;
}

bool check_old_sample_after_many_refreshes() {
    fixture = {};
    FramePoolScreencap capture;
    auto pending = take_sample(capture, 1);
    pending.image = pending.image.clone();
    capture.idle_refresh_ = true;
    for (uint64_t id = 2; id <= 64; ++id) {
        if (take_sample(capture, id).image.empty()) return false;
    }
    capture.idle_refresh_ = false;
    if (!check_delivery(capture, pending, "pending after 63 unchanged refreshes", MAA_WS_OK)) return false;
    ++capture.capture_session_;
    return check_delivery(capture, pending, "old pending after session change", MAA_WS_TARGET_CHANGED);
}
}

namespace {
enum class Injection { layout, closed, cancelled, deadline, aged };
FramePoolScreencap* transaction_capture = nullptr;
uint64_t native_now = 100;
Injection at_clone;

void inject_at_clone(mws::CaptureOperation& op) {
    switch (at_clone) {
    case Injection::layout: --fixture.physical_bounds.left; break;
    case Injection::closed: transaction_capture->source_closed_->store(true); break;
    case Injection::cancelled: op.cancellation->request(); break;
    case Injection::deadline: op.deadline_ns = 0; break;
    case Injection::aged: native_now += 51; break;
    }
}

bool check_clone_boundary(bool replay, bool idle, Injection injection, uint32_t expected,
                          bool fail_close_signal = false) {
    fixture = {};
    FramePoolScreencap capture;
    native_now = 100;
    capture.operation_ = std::make_shared<mws::CaptureOperation>();
    auto& op = *capture.operation_;
    op.native_now_ns = [] { return native_now; };
    op.max_native_sample_age_ns = 50;
    mws::CaptureCancellationTestAccess::arm(op);
    const auto seed = capture.screencap();
    if (!seed || !capture.cached_frame_ || capture.native_sample_time_ != 1 || capture.next_sample_ != 1) return false;
    const auto session = capture.capture_session_;
    capture.worker_->fail_signal = fail_close_signal;
    capture.idle_refresh_ = idle;
    capture.timeout = replay;
    capture.next_native_time = 2;
    if (!replay) native_now = 200;
    transaction_capture = &capture;
    at_clone = injection;
    auto& hook = replay ? mws::after_replay_clone : mws::after_new_clone;
    hook = inject_at_clone;
    const auto frame = capture.screencap();
    hook = nullptr;
    transaction_capture = nullptr;
    const auto error = idle ? capture.error_ : capture.foreground_error_;
    const bool closed = injection == Injection::closed;
    const bool invalidated = !capture.cached_frame_ && capture.next_sample_ == 1 &&
        capture.native_sample_time_ == (closed ? 0 : 1) && capture.teardowns == unsigned(closed) &&
        capture.capture_session_ == session + unsigned(closed);
    if (frame || error.code != expected || !invalidated || (idle && capture.foreground_error_.code != MAA_WS_OK)) {
        std::fprintf(stderr, "post-clone replay=%d idle=%d injection=%d: frame=%d error=%u cached=%d watermark=%lld id=%llu teardown=%u\n",
            replay, idle, int(injection), bool(frame), error.code, capture.cached_frame_.has_value(),
            static_cast<long long>(capture.native_sample_time_), static_cast<unsigned long long>(capture.next_sample_), capture.teardowns);
        return false;
    }
    // Even if the old geometry returns, no previously cached pixels may replay.
    fixture.physical_bounds.left = 150;
    capture.idle_refresh_ = false;
    op.deadline_ns = UINT64_MAX;
    mws::CaptureCancellationTestAccess::arm(op);
    native_now = 100;
    capture.timeout = true;
    if (closed) {
        // A Closed item stays latched until inactive(); no reconnect or cache replay is attempted.
        if (capture.screencap() || capture.foreground_error_.code != MAA_WS_TARGET_CHANGED || capture.teardowns != 1) return false;
        if (capture.screencap() || capture.foreground_error_.code != MAA_WS_TARGET_CHANGED || capture.teardowns != 1) return false;
        capture.inactive();
    }
    if (capture.screencap() || capture.foreground_error_.code != MAA_WS_TIMEOUT) return false;
    capture.timeout = false;
    native_now = 200;
    const auto recovered = capture.screencap();
    return recovered && recovered->sample.sample_id == 2 && recovered->image.data[0] == 2;
}

bool check_late_crop_check(Injection injection, uint32_t expected, bool library_age_only = false,
                           bool close_as_well = false) {
    fixture = {};
    FramePoolScreencap capture;
    auto op = std::make_shared<CaptureOperation>();
    capture.operation_ = op;
    if (library_age_only) {
        op->max_sample_age_ns = 1'000'000'000;
    } else {
        op->max_native_sample_age_ns = 50;
        op->native_now_ns = [] { return native_now; };
    }
    native_now = 100;
    mws::CaptureCancellationTestAccess::arm(*op);
    const auto seed = capture.screencap();
    if (!seed || !capture.cached_frame_) return false;
    native_now = 200;
    capture.next_native_time = 2;
    transaction_capture = &capture;
    at_clone = injection;
    mws::after_new_clone = close_as_well ? +[](CaptureOperation&) {
        fixture.on_dwm = [] {
            transaction_capture->source_closed_->store(true);
            inject_at_clone(*transaction_capture->operation_);
        };
    } : +[](CaptureOperation&) {
        fixture.on_dwm = [] {
            auto& operation = *transaction_capture->operation_;
            if (operation.max_sample_age_ns) operation.max_sample_age_ns = 1;
            else inject_at_clone(operation);
        };
    };
    const auto frame = capture.screencap();
    mws::after_new_clone = nullptr;
    transaction_capture = nullptr;
    const bool ok = !frame && !capture.cached_frame_ && capture.foreground_error_.code == expected &&
        capture.teardowns == unsigned(close_as_well) &&
        (library_age_only || (capture.next_sample_ == 1 && capture.native_sample_time_ == (close_as_well ? 0 : 1)));
    if (!ok) std::fprintf(stderr, "late crop injection=%d library=%d closed=%d: frame=%d code=%u teardown=%u\n",
        int(injection), library_age_only, close_as_well, bool(frame), capture.foreground_error_.code, capture.teardowns);
    return ok;
}

bool check_split_baselines(bool lose_dwm) {
    fixture = {};
    fixture.invisible_border = 1;
    fixture.change_before_window_rect = true;
    fixture.lose_dwm_before_confirmation = lose_dwm;
    FramePoolScreencap capture;
    auto pending = take_sample(capture, 1);
    if (!lose_dwm && pending.image.empty()) return capture.error_.code == MAA_WS_LAYOUT_CHANGED;
    pending.image = pending.image.clone();
    fixture.dwm_works = false;
    const bool rejected = check_delivery(capture, pending, "bounds moved between recording DWM and GetWindowRect", MAA_WS_CAPTURE_FAILED);
    if (!lose_dwm) return rejected;
    // A failed confirmation discards only the secondary baseline; the
    // original crop can still be verified if the original DWM bounds return.
    fixture.dwm_works = true;
    fixture.physical_bounds.left = 150;
    return rejected && check_delivery(capture, pending, "original DWM recovered", MAA_WS_OK);
}
}

int main() {
    bool ok = true;
    ok &= check_clone_boundary(false, false, Injection::layout, MAA_WS_LAYOUT_CHANGED);
    ok &= check_clone_boundary(false, true, Injection::layout, MAA_WS_LAYOUT_CHANGED);
    ok &= check_clone_boundary(true, false, Injection::closed, MAA_WS_TARGET_CHANGED);
    ok &= check_clone_boundary(true, false, Injection::closed, MAA_WS_TARGET_CHANGED, true);
    ok &= check_clone_boundary(false, false, Injection::cancelled, MAA_WS_CANCELLED);
    ok &= check_clone_boundary(false, false, Injection::deadline, MAA_WS_DEADLINE_EXCEEDED);
    ok &= check_clone_boundary(false, false, Injection::aged, MAA_WS_STALE_FRAME);
    ok &= check_late_crop_check(Injection::aged, MAA_WS_STALE_FRAME);
    ok &= check_late_crop_check(Injection::aged, MAA_WS_STALE_FRAME, true);
    ok &= check_late_crop_check(Injection::cancelled, MAA_WS_CANCELLED, false, true);
    ok &= check_late_crop_check(Injection::deadline, MAA_WS_DEADLINE_EXCEEDED, false, true);
    ok &= check_split_baselines(false);
    ok &= check_split_baselines(true);
    ok &= check("DWM, unaware host", DPI_AWARENESS_CONTEXT_UNAWARE, true);
    ok &= check("DWM, system-aware host", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, true);
    ok &= check("DWM, PMv2 host", DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, true);
    ok &= check("fallback, PMv2 host", DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, false);
    ok &= check("fallback, unaware host", DPI_AWARENESS_CONTEXT_UNAWARE, false);
    ok &= check("fallback, system-aware host", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, false);
    ok &= check("DWM, changed border", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, true, Publication::changed);
    ok &= check("fallback, changed border", DPI_AWARENESS_CONTEXT_UNAWARE, false, Publication::changed);
    ok &= check("fallback, GetWindowRect failure", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, false, Publication::window_rect_fails);
    ok &= check("fallback, PMv2 switch failure", DPI_AWARENESS_CONTEXT_UNAWARE, false, Publication::dpi_switch_fails);
    ok &= check("DWM, no extra PMv2 switch", DPI_AWARENESS_CONTEXT_UNAWARE, true, Publication::dpi_switch_fails);
    ok &= check_refresh(false);
    ok &= check_refresh(true);
    ok &= check_old_sample_after_many_refreshes();
    ok &= check_bounds_source_switch(true, false);
    ok &= check_bounds_source_switch(false, false);
    ok &= check_bounds_source_switch(true, true);
    ok &= check_bounds_source_switch(false, true);
    ok &= check_missing_secondary_bounds();
    return ok ? 0 : 1;
}
