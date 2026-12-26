#include "maa-capture/Windows/FramePoolScreencap.h"
#include "NativeSampleClock.hpp"

#if MWS_FRAMEPOOL_AVAILABLE

#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include <thread>
#include <cstdio>
#include <future>
#include <mutex>
#include <roapi.h>

#include "maa-capture/Windows/HwndUtils.hpp"
#include "maa-capture/Logger.h"
#include "maa-capture/Image.hpp"

MWS_NS_BEGIN
namespace detail {
struct FramePoolImageEvidence {
    std::optional<RECT> dwm;
    std::optional<RECT> window;

    static std::shared_ptr<const FramePoolImageEvidence> get(const Image& image) {
        return image.buffer_evidence();
    }
    static void attach(Image& image, FramePoolImageEvidence evidence) {
        image.set_buffer_evidence(std::make_shared<const FramePoolImageEvidence>(std::move(evidence)));
    }
};
}
namespace {
using detail::FramePoolImageEvidence;
void pump_framepool_messages();
// Bound each sleep independently of the operation deadline. Use a relative
// timer: neither the library clock nor a QPC stamp is a Win32 absolute time.
struct NativeWait {
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                         TIMER_MODIFY_STATE | SYNCHRONIZE);
    ~NativeWait() { if (timer) CloseHandle(timer); }
    static uint64_t now() { return capture_clock_ns(); }
    bool pause(uint64_t ticks) const {
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(ticks);
        if (!timer || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) return false;
        const auto result = MsgWaitForMultipleObjectsEx(1, &timer, 1, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED) return false;
        if (result == WAIT_OBJECT_0 + 1) pump_framepool_messages();
        return true;
    }
};

MaaWSError framepool_error(const char* message, HRESULT code) {
    return capture_error(code == E_ACCESSDENIED ? MAA_WS_PERMISSION_DENIED : MAA_WS_CAPTURE_FAILED,
        MAA_WS_STAGE_CAPTURE, message, MAA_WS_METHOD_FRAMEPOOL, code, "HRESULT");
}
MaaWSError framepool_win32_error(const char* message, DWORD code) {
    return capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, message, MAA_WS_METHOD_FRAMEPOOL,
        code, code ? "Win32" : "");
}

enum class BoundsQuery { PreferDwm, RecordBoth, RequireWindowRect };

std::optional<FramePoolImageEvidence> query_framepool_bounds(HWND hwnd, BoundsQuery query, MaaWSError& error) {
    FramePoolImageEvidence result;
    RECT bounds {};
    const auto dwm = DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
    if (SUCCEEDED(dwm)) {
        result.dwm = bounds;
        if (query == BoundsQuery::PreferDwm) return result;
    }

    // GetWindowRect is DPI-virtualized. Publication can run on a caller whose
    // DPI context the base validation has already restored, unlike readback.
    const char* fallback_api = "SetThreadDpiAwarenessContext";
    DWORD fallback;
    SetLastError(ERROR_SUCCESS);
    if (const auto previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        struct RestoreDpi {
            DPI_AWARENESS_CONTEXT previous;
            ~RestoreDpi() { SetThreadDpiAwarenessContext(previous); }
        } restore { previous };
        SetLastError(ERROR_SUCCESS);
        if (GetWindowRect(hwnd, &bounds)) {
            if (result.dwm && query == BoundsQuery::RecordBoth) {
                // Bracket the fallback read with the actual crop source. If
                // DWM stops answering, keep only the original DWM baseline.
                RECT confirm {};
                if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &confirm, sizeof(confirm)))) return result;
                if (!EqualRect(&*result.dwm, &confirm)) {
                    error = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE,
                                          "FramePool crop changed while recording bounds", MAA_WS_METHOD_FRAMEPOOL);
                    return std::nullopt;
                }
            }
            result.window = bounds;
            return result;
        }
        fallback = GetLastError(); // Save it before restoring the thread context.
        fallback_api = "GetWindowRect";
    } else {
        fallback = GetLastError();
    }
    // A secondary baseline is opportunistic; it is not needed for a DWM-to-DWM check.
    if (result.dwm && query == BoundsQuery::RecordBoth) return result;
    // One native code fits the public error. Keep the other cause in the message.
    char message[128];
    std::snprintf(message, sizeof(message), "FramePool bounds failed (DwmGetWindowAttribute: 0x%08lX; %s: %lu)",
        static_cast<unsigned long>(dwm), fallback_api, static_cast<unsigned long>(fallback));
    error = fallback ? framepool_win32_error(message, fallback) : framepool_error(message, FAILED(dwm) ? dwm : E_FAIL);
    return std::nullopt;
}

void pump_framepool_messages() {
    // WinRT control messages must run on the thread that created the item.
    // Bound the batch so a busy queue cannot starve tasks, shutdown or frame deadlines.
    MSG msg {};
    for (unsigned i = 0; i < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

uint64_t timer_ticks(uint64_t lead, uint64_t remaining) {
    // Round the target up, but never round the available budget up. For a
    // sub-tick remainder just recheck the clocks without arming a timer.
    return std::min(lead / 100 + (lead % 100 != 0), remaining / 100);
}

// Never replace the caller's error with an idle refresh result.
struct ForegroundReport {
    MaaWSError* destination;
    const MaaWSError& error;
    ~ForegroundReport() { if (destination) *destination = error; }
};

struct IdleRefreshScope {
    bool& flag;
    explicit IdleRefreshScope(bool& value) : flag(value) { flag = true; }
    ~IdleRefreshScope() { flag = false; }
};

bool validate_crop_evidence(HWND hwnd, const Image& image, uint64_t method, MaaWSError& error) {
    const auto sampled = FramePoolImageEvidence::get(image);
    if (!sampled) {
        error = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool sample has no crop evidence", method);
        return false;
    }
    const auto bounds = query_framepool_bounds(hwnd, sampled->dwm ? BoundsQuery::PreferDwm : BoundsQuery::RequireWindowRect, error);
    if (!bounds) return false;
    // DWM excludes invisible borders; compare only measurements from the
    // same API, preferring the actual crop baseline whenever available.
    const bool use_dwm = sampled->dwm && bounds->dwm;
    const auto& before = use_dwm ? sampled->dwm : sampled->window;
    const auto& after = use_dwm ? bounds->dwm : bounds->window;
    if (!before || !after) {
        error = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool crop bounds have no common source", method);
        return false;
    }
    if (!EqualRect(&*before, &*after)) {
        error = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "FramePool crop changed before publication", method);
        return false;
    }
    return true;
}
}

struct FramePoolScreencap::Worker {
    using Task = std::packaged_task<std::optional<Image>()>;
    struct WakeEvent {
        HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr); // auto-reset
        ~WakeEvent() { if (handle) CloseHandle(handle); }
    } wake;
    std::mutex mutex;
    std::optional<Task> pending;
    bool initialized_ok = false;
    // Destroyed first: join before the event, mutex, or pending task is destroyed.
    std::jthread thread;
    explicit Worker(FramePoolScreencap* owner) {
        if (!wake.handle) {
            owner->error_ = framepool_win32_error("FramePool worker CreateEventW failed", GetLastError());
            return;
        }
        std::promise<void> initialized;
        auto started = initialized.get_future();
        thread = std::jthread([this, owner, init = std::move(initialized)](std::stop_token stop) mutable {
            const auto hr = RoInitialize(RO_INIT_MULTITHREADED);
            if (FAILED(hr)) {
                owner->error_ = framepool_error("FramePool worker RoInitialize failed", hr);
                init.set_value();
                return;
            }
            SetLastError(ERROR_SUCCESS);
            auto old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            if (!old) {
                owner->error_ = framepool_win32_error("FramePool worker SetThreadDpiAwarenessContext failed", GetLastError());
                RoUninitialize();
                init.set_value();
                return;
            }
            initialized_ok = true;
            init.set_value();
            bool wait_failed = false;
            for (;;) {
                const DWORD result = MsgWaitForMultipleObjectsEx(1, &wake.handle,
                    owner->cache_timeout_ ? 4 : INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (result == WAIT_FAILED) {
                    // Do not strand a caller with a queued task, even if the
                    // message-aware wait fails. The fallback is only for this error path.
                    const auto native = GetLastError();
                    if (!wait_failed) LogWarn << "FramePool worker message wait failed" << VAR(native);
                    std::this_thread::sleep_for(std::chrono::milliseconds(4));
                }
                wait_failed = result == WAIT_FAILED;
                if (stop.stop_requested()) break;
                // Even when a task and messages are both ready, dispatch a batch
                // before capture starts. No task mutex is held while dispatching.
                pump_framepool_messages();
                std::optional<Task> task;
                {
                    std::lock_guard lock(mutex);
                    task.swap(pending);
                }
                if (task) {
                    (*task)(); // packaged_task transfers exceptions to the caller
                    continue;
                }
                // A host capture may hold capture_mutex_ while waiting for its
                // request; never block the worker on background refresh.
                std::unique_lock capture_lock(owner->capture_mutex_, std::try_to_lock);
                if (capture_lock && owner->cache_timeout_ && owner->cached_frame_ && owner->frame_ready_ && owner->frame_ready_->exchange(false)) {
                    IdleRefreshScope refresh(owner->idle_refresh_);
                    // Isolate strict native refreshes from a racing bind. Non-strict
                    // operations retain their library-age and freshness checks.
                    const bool isolate = owner->operation_ && owner->operation_->max_native_sample_age_ns;
                    auto bound = isolate ? std::move(owner->operation_) : nullptr;
                    // Run our publication transaction, not a host override on the worker.
                    try { owner->FramePoolScreencap::screencap(); }
                    catch (...) { try { owner->uninit(); } catch (...) {} }
                    if (isolate) owner->operation_ = std::move(bound);
                }
            }
            owner->uninit();
            winrt::clear_factory_cache();
            if (old) SetThreadDpiAwarenessContext(old);
            RoUninitialize();
        });
        started.get();
    }
    ~Worker() {
        if (thread.request_stop()) SetEvent(wake.handle);
    }
    std::optional<Image> invoke(std::function<std::optional<Image>()> operation) {
        Task task(std::move(operation)); auto result = task.get_future();
        {
            std::lock_guard lock(mutex);
            pending.emplace(std::move(task));
            if (!SetEvent(wake.handle)) {
                const auto native = GetLastError();
                pending.reset();
                winrt::throw_hresult(HRESULT_FROM_WIN32(native ? native : ERROR_GEN_FAILURE));
            }
        }
        return result.get();
    }
};
FramePoolScreencap::FramePoolScreencap(CaptureTarget target, bool cache_timeout)
    : TargetScreencapBase(target, MAA_WS_METHOD_FRAMEPOOL, cache_timeout)
    , hwnd_(reinterpret_cast<HWND>(static_cast<uintptr_t>(target.window_id))) {}
FramePoolScreencap::~FramePoolScreencap() { worker_.reset(); }
std::optional<CaptureFrame> FramePoolScreencap::screencap() {
    std::lock_guard lock(capture_mutex_);
    // Strict idle refresh retains the native clock, not the foreground budget.
    if (!idle_refresh_)
        strict_native_now_ns_ = operation_ && operation_->max_native_sample_age_ns ? operation_->native_now_ns : nullptr;
    // Only the sample transaction can publish or cache this image. Raw
    // capture_image() callers do not need a second rectangle or evidence.
    capturing_sample_ = true;
    OnScopeLeave([&] { capturing_sample_ = false; });
    auto frame = sample_frame(strict_native_now_ns_ != nullptr);
    const bool new_sample = frame && (frame->sample.flags & MAA_WS_SAMPLE_NEW);
    // The base checks new samples' client geometry after cloning, but that
    // qualified check cannot detect a change to just the outer crop bounds.
    // For replay, the base already calls the derived validation after cloning.
    bool valid = true;
    if (new_sample && !report_closed_item()) {
        valid = validate_crop_evidence(hwnd_, frame->image, method_, error_);
        if (valid && operation_) valid = operation_->accepts(*frame, error_);
    }
    // Closed may have caused the base to discard the frame (e.g. during
    // replay validation). Tear down even if there is no frame left to reject.
    if (cap_item_ && report_closed_item()) {
        // When the base already discarded the frame, the next read normally
        // observes Closed before reopening. Preserve that notice, not the item.
        auto pending_close = !frame && !idle_refresh_ ? source_closed_ : nullptr;
        // An active item is created only by the worker. Idle refresh is
        // already there; a foreground caller must marshal teardown.
        if (idle_refresh_) {
            uninit();
        } else if (worker_) {
            try {
                worker_->invoke([this]() -> std::optional<Image> { uninit(); return {}; });
                source_closed_ = std::move(pending_close);
            } catch (const winrt::hresult_error&) {
                // Leave teardown to the worker's shutdown path if its
                // task could not be signalled; retain the publication error.
                worker_.reset();
            }
        }
        frame.reset();
    }
    // Crop validation and Closed cleanup may block. Give interruption priority.
    if (operation_ && !operation_->check(error_, method_)) {
        invalidate_cache("interrupted");
        frame.reset();
    } else if (!valid) {
        invalidate_cache(error_.code == MAA_WS_STALE_FRAME ? "freshness" : "crop");
        frame.reset();
    }
    // Both idle and foreground reads commit under the same capture lock.
    // Only commit the original (100 ns) watermark after publication succeeds.
    if (frame && strict_native_now_ns_ && new_sample) {
        native_sample_time_ = static_cast<int64_t>(frame->sample.native_sampled_at_ns / 100);
        next_sample_ = frame->sample.sample_id;
    }
    ForegroundReport report{idle_refresh_ ? nullptr : &foreground_error_, error_};
    return frame;
}
bool FramePoolScreencap::validate_source() {
    std::lock_guard lock(capture_mutex_);
    const bool valid = TargetScreencapBase::validate_source();
    foreground_error_ = error_; return valid;
}
bool FramePoolScreencap::validate_pending_frame(const CaptureFrame& frame) {
    std::lock_guard lock(capture_mutex_);
    ForegroundReport report{idle_refresh_ ? nullptr : &foreground_error_, error_};
    if (!TargetScreencapBase::validate_pending_frame(frame)) return false;
    if (report_closed_item()) return false;
    const bool valid = validate_crop_evidence(hwnd_, frame.image, method_, error_);
    return !report_closed_item() && valid;
}
void FramePoolScreencap::inactive() {
    std::lock_guard lock(capture_mutex_);
    if (worker_) worker_->invoke([this]() -> std::optional<Image> { uninit(); return {}; });
    worker_.reset();
    source_closed_requires_reconnect_ = false;
    source_closed_.reset();
    invalidate_session();
}
std::optional<Image> FramePoolScreencap::capture_image() {
    // The base screencap transaction already holds this recursive mutex; direct
    // calls to the backend also need to exclude the background cache refresh.
    std::lock_guard lock(capture_mutex_);
    ForegroundReport report{idle_refresh_ ? nullptr : &foreground_error_, error_};
    try {
        if (idle_refresh_) return capture_on_worker(ReadMode::IdleRefresh);
        error_ = capture_error(MAA_WS_OK, 0, "");
        if (!worker_) {
            auto worker = std::make_unique<Worker>(this);
            if (!worker->initialized_ok) return std::nullopt;
            worker_ = std::move(worker);
        }
        return worker_->invoke([this] {
            // Catch an arrival that raced with the host's request before it
            // drains the old queue. It belongs to this already validated
            // session and passes the same source/size publication checks.
            if (cache_timeout_ && cached_frame_ && frame_ready_ && frame_ready_->exchange(false)) {
                auto queued = capture_on_worker(ReadMode::QueuedForeground);
                if (queued || error_.code != MAA_WS_TIMEOUT) return queued;
            }
            error_ = capture_error(MAA_WS_OK, 0, "");
            return capture_on_worker(ReadMode::Foreground);
        });
    } catch (const winrt::hresult_error& e) {
        invalidate_session();
        error_ = framepool_error("FramePool worker failed", e.code());
        return {};
    }
}

bool FramePoolScreencap::report_closed_item() {
    if (source_closed_ && source_closed_->load()) source_closed_requires_reconnect_ = true;
    if (!source_closed_requires_reconnect_) return false;
    error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "FramePool capture item closed before publication", method_);
    // A background refresh must never replace the caller's foreground error.
    if (!idle_refresh_) foreground_error_ = error_;
    return true;
}

std::optional<Image> FramePoolScreencap::capture_on_worker(ReadMode mode)
{
    if (!hwnd_) {
        error_ = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "FramePool has no window handle", method_);
        return std::nullopt;
    }
    if (!cap_frame_pool_) {
        // A Closed item requires inactive() before the same HWND may reconnect.
        if (report_closed_item()) return std::nullopt;
        if (!init()) {
            LogError << "init failed";
            uninit();
            return std::nullopt;
        }
    }

    if (report_closed_item()) {
        uninit();
        return std::nullopt;
    }
    const bool size_ok = check_and_handle_size_changed();
    if (report_closed_item()) {
        uninit();
        return std::nullopt;
    }
    if (!size_ok) return std::nullopt;

    auto image = read_frame_on_worker(mode);
    pump_framepool_messages();
    // Readback has released its native frame and unmapped the texture. Only
    // now may we tear down the session, including any replayable sample.
    if (report_closed_item()) {
        uninit();
        return std::nullopt;
    }
    return image;
}

bool FramePoolScreencap::validate_native_time(uint64_t stamp, ReadMode mode)
{
    constexpr uint64_t budget = 5'000'000;
    auto stale = [&](const char* message) {
        error_ = capture_error(MAA_WS_STALE_FRAME, operation_ ? operation_->stage : MAA_WS_STAGE_CAPTURE,
                               message, method_);
        return false;
    };
    if (!stamp) return stale("Invalid FramePool native sample time");
    auto current = strict_native_now_ns_();
    if (!current) return stale("Native clock is unavailable");
    // A valid duplicate is no update, not a new over-age candidate. Invalid
    // evidence above must never be converted into a replayable timeout.
    if (stamp <= current) {
        if (native_sample_time_ > 0 && stamp / 100 <= static_cast<uint64_t>(native_sample_time_)) return true;
        return mode == ReadMode::IdleRefresh || !operation_ || operation_->accepts_native_time(stamp, current, method_, error_);
    }
    // A foreground request may own a queued frame. Idle cache refresh must
    // never wait, even if an operation happens to be bound to the backend.
    if (mode == ReadMode::IdleRefresh || !operation_) return stale("Native sample time is in the future");

    const auto lead = stamp - current;
    if (lead > budget) {
        if (diagnostics_) LogDebug << "event=native_wait outcome=distant lead_ns=" << lead << " elapsed_ns=0 stage=" << operation_->stage;
        return stale("FramePool native lead exceeds wait budget");
    }
    const auto start = NativeWait::now();
    NativeWait timer;
    for (;;) {
        if (!operation_->check(error_, method_) || report_closed_item()) return false;
        // Timer creation and each previous wake can consume the entire lead.
        // Re-read QPC before deciding whether this frame still needs a wait.
        const auto next = strict_native_now_ns_();
        if (!operation_->check(error_, method_) || report_closed_item()) return false;
        if (!next) return stale("Native clock is unavailable");
        if (next < current) return stale("FramePool native clock moved backwards");
        current = next;
        if (current >= stamp) {
            // Check before mapping or advancing the duplicate watermark. The
            // public checks still run after readback and at final delivery.
            const bool accepted = operation_->accepts_native_time(stamp, current, method_, error_);
            if (diagnostics_) LogDebug << "event=native_wait outcome=" << (accepted ? "ready" : "old")
                                       << " lead_ns=" << lead << " elapsed_ns=" << (NativeWait::now() - start) << " stage=" << operation_->stage;
            return accepted;
        }
        // Both limits must use the same steady-clock snapshot. A scheduling
        // pause before this read counts against both, not just the operation.
        const auto now = NativeWait::now();
        if (now >= operation_->deadline_ns) {
            operation_->check(error_, method_);
            return false;
        }
        const auto elapsed = now - start;
        if (elapsed >= budget) {
            if (diagnostics_) LogDebug << "event=native_wait outcome=expired lead_ns=" << lead << " elapsed_ns=" << elapsed << " stage=" << operation_->stage;
            return stale("FramePool native wait expired");
        }
        const auto remaining = std::min<uint64_t>({budget - elapsed, operation_->deadline_ns - now, 1'000'000});
        const auto ticks = timer_ticks(stamp - current, remaining);
        if (ticks && !timer.pause(ticks)) {
            const auto failure = GetLastError();
            if (operation_->check(error_, method_)) {
                error_ = framepool_win32_error("FramePool native timer failed", failure);
                error_.stage = operation_->stage;
            }
            return false;
        }
    }
}

std::optional<Image> FramePoolScreencap::read_frame_on_worker(ReadMode mode)
{
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame = nullptr;

    try {
        if (mode != ReadMode::Foreground) {
            frame = cap_frame_pool_.TryGetNextFrame();
        } else {
            // Allow 16 queued samples plus one emptiness probe. A frame from
            // that final probe is still queued, not a fresh sample to publish.
            constexpr unsigned drain_budget = 16;
            for (unsigned drained = 0; ; ++drained) {
                if (operation_ && !operation_->check(error_, method_)) return {};
                auto old_frame = cap_frame_pool_.TryGetNextFrame();
                if (report_closed_item()) return std::nullopt;
                if (!old_frame) break;
                old_frame.Close();
                if (report_closed_item()) return std::nullopt;
                if (drained == drain_budget) {
                    // A continuously refilling queue is not a replayable timeout.
                    error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool queue did not drain within its frame budget", method_);
                    uninit(); return {};
                }
            }

            using namespace std::chrono_literals;
            auto start_time = std::chrono::steady_clock::now();
            while (duration_since(start_time) < 2000ms) {
                if (operation_ && !operation_->check(error_,method_)) return {};
                MsgWaitForMultipleObjectsEx(0, nullptr, 2, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                pump_framepool_messages();
                if (report_closed_item()) return std::nullopt;
                frame = cap_frame_pool_.TryGetNextFrame();
                if (report_closed_item()) return std::nullopt;
                if (frame) break;
            }
        }
    } catch (const winrt::hresult_error& e) {
        if (report_closed_item()) return std::nullopt;
        LogError << "Failed to get frame" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
        error_ = framepool_error("FramePool failed to get a frame", e.code());
        uninit();
        return std::nullopt;
    }

    if (report_closed_item()) return std::nullopt;
    if (!frame) {
        const auto removed = d3d_device_->GetDeviceRemovedReason();
        if (FAILED(removed)) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool device was lost", method_, removed, "HRESULT");
            uninit(); return {};
        }
        error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "FramePool timed out", method_);
        return std::nullopt;
    }

    int64_t native_time;
    uint64_t native_ns;
    // Keep the surface alive through the texture copy, as well as the frame.
    decltype(frame.Surface()) surface{nullptr};
    winrt::com_ptr<ID3D11Texture2D> texture = nullptr;
    const char* step = "FramePool Surface query failed";
    winrt::Windows::Graphics::SizeInt32 content_size {};
    try {
        surface = frame.Surface();
        if (!surface) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool frame has no surface", method_);
            return std::nullopt;
        }
        step = "FramePool SystemRelativeTime failed";
        try {
            native_time = frame.SystemRelativeTime().count();
        } catch (const winrt::hresult_error& e) {
            // Only E_UNEXPECTED from the timestamp getter means missing time
            // evidence here. Keep permission, device and other errors intact.
            const HRESULT hr = e.code();
            if (!strict_native_now_ns_ || hr != E_UNEXPECTED) throw;
            error_ = capture_error(MAA_WS_STALE_FRAME, operation_ ? operation_->stage : MAA_WS_STAGE_CAPTURE,
                                   step, method_, hr, "HRESULT");
            invalidate_session();
            return std::nullopt;
        }
        // Do not poison the duplicate watermark or the idle cache with a
        // future timestamp. It could otherwise become replayable later.
        // WinRT TimeSpan uses 100 ns units in the QPC clock domain.
        native_ns = mws::detail::native_counter_to_ns(native_time, 10'000'000);
        if (strict_native_now_ns_ && !validate_native_time(native_ns, mode)) return std::nullopt;
        if (native_time <= native_sample_time_) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "FramePool had no newer native sample", method_);
            return std::nullopt;
        }
        step = "FramePool query for IDirect3DDxgiInterfaceAccess failed";
        auto access = surface.as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        const auto hr = access->GetInterface(winrt::guid_of<ID3D11Texture2D>(), texture.put_void());
        if (FAILED(hr)) {
            error_ = framepool_error("FramePool GetInterface for ID3D11Texture2D failed", hr);
            return std::nullopt;
        }
        if (!texture) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool GetInterface returned no texture", method_);
            return std::nullopt;
        }
        step = "FramePool ContentSize failed";
        content_size = frame.ContentSize();
    } catch (const winrt::hresult_error& e) {
        error_ = framepool_error(step, e.code());
        invalidate_session();
        return std::nullopt;
    }

    D3D11_TEXTURE2D_DESC captured_desc {};
    texture->GetDesc(&captured_desc);
    if (content_size.Width != last_capture_size_.first || content_size.Height != last_capture_size_.second
        || content_size.Width <= 0 || content_size.Height <= 0
        || captured_desc.Width != UINT(content_size.Width) || captured_desc.Height != UINT(content_size.Height)) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool delivered a texture from an old content size", method_);
        uninit(); return {};
    }

    if (!readable_texture_ && !init_texture(texture)) return std::nullopt;
    if (!d3d_context_) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool readback requires a D3D11 device context", method_);
        return std::nullopt;
    }
    d3d_context_->CopyResource(readable_texture_.get(), texture.get());

    D3D11_MAPPED_SUBRESOURCE mapped {};
    const auto hr = d3d_context_->Map(readable_texture_.get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        error_ = framepool_error("FramePool texture Map failed", hr);
        return std::nullopt;
    }
    OnScopeLeave([&]() { d3d_context_->Unmap(readable_texture_.get(), 0); });
    if (!mapped.pData || mapped.RowPitch < uint64_t(texture_desc_.Width) * 4) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool Map returned invalid BGRA storage", method_);
        return std::nullopt;
    }

    Image raw = Image::wrap(texture_desc_.Height, texture_desc_.Width, 4, mapped.pData, mapped.RowPitch);

    RECT client_rect {};
    SetLastError(ERROR_SUCCESS);
    if (!GetClientRect(hwnd_, &client_rect)) {
        error_ = framepool_win32_error("GetClientRect failed for FramePool crop", GetLastError());
        return std::nullopt;
    }
    const auto width = int64_t(client_rect.right) - client_rect.left;
    const auto height = int64_t(client_rect.bottom) - client_rect.top;
    if (width <= 0 || height <= 0) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool has an empty or invalid client area", method_);
        return std::nullopt;
    }

    POINT client_origin { client_rect.left, client_rect.top };
    SetLastError(ERROR_SUCCESS);
    if (!ClientToScreen(hwnd_, &client_origin)) {
        error_ = framepool_win32_error("ClientToScreen failed for FramePool crop", GetLastError());
        return std::nullopt;
    }

    auto bounds = query_framepool_bounds(hwnd_, capturing_sample_ ? BoundsQuery::RecordBoth : BoundsQuery::PreferDwm, error_);
    if (!bounds) return std::nullopt;
    const auto& frame_rect = bounds->dwm ? *bounds->dwm : *bounds->window;
    if (frame_rect.right <= frame_rect.left || frame_rect.bottom <= frame_rect.top) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool has empty or invalid frame bounds", method_);
        return std::nullopt;
    }
    const auto x = int64_t(client_origin.x) - frame_rect.left;
    const auto y = int64_t(client_origin.y) - frame_rect.top;
    if (x < 0 || y < 0 || x + width > raw.cols || y + height > raw.rows) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool content bounds do not fit buffer", method_);
        return std::nullopt;
    }

    Image image = raw.roi(int(x), int(y), int(width), int(height));

    Image result = bgra_to_bgr(image);
    if (capturing_sample_ && !result.empty()) FramePoolImageEvidence::attach(result, std::move(*bounds));
    if (!strict_native_now_ns_) native_sample_time_ = native_time;
    native_sampled_at_ns_ = native_ns;
    return result;
}

bool FramePoolScreencap::init()
{
    using namespace winrt::Windows::Graphics::Capture;
    const char* step = "FramePool D3D11CreateDevice failed";
    try {
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            d3d_device_.put(), nullptr, d3d_context_.put()));
        if (!d3d_device_ || !d3d_context_) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool D3D11CreateDevice returned no device or context", method_);
            return false;
        }

        step = "FramePool GraphicsCaptureItem activation failed";
        auto factory = winrt::get_activation_factory<GraphicsCaptureItem>();
        step = "FramePool query for IGraphicsCaptureItemInterop failed";
        auto interop = factory.as<IGraphicsCaptureItemInterop>();
        step = "FramePool CreateForWindow failed";
        winrt::check_hresult(interop->CreateForWindow(hwnd_,
            winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(), winrt::put_abi(cap_item_)));
        if (!cap_item_) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool CreateForWindow returned no capture item", method_);
            return false;
        }
        step = "FramePool GraphicsCaptureItem::Closed registration failed";
        auto closed = std::make_shared<std::atomic_bool>(false);
        closed_token_ = cap_item_.Closed([closed](auto&&, auto&&) { closed->store(true); });
        source_closed_ = std::move(closed);

        step = "FramePool GraphicsCaptureItem::Size failed";
        const auto item_size = cap_item_.Size();
        if (item_size.Width <= 0 || item_size.Height <= 0) {
            error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool capture item has an invalid size", method_);
            return false;
        }
        if (!IsWindow(hwnd_)) {
            error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "FramePool window no longer exists", method_);
            return false;
        }
        if (!IsWindowVisible(hwnd_)) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool window is not visible", method_);
            return false;
        }

        step = "FramePool query for IDXGIDevice failed";
        auto dxgi_device = d3d_device_.as<IDXGIDevice>();
        winrt::com_ptr<IInspectable> inspectable;
        step = "FramePool CreateDirect3D11DeviceFromDXGIDevice failed";
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi_device.get(), inspectable.put()));
        if (!inspectable) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool device interop returned no object", method_);
            return false;
        }
        step = "FramePool query for IDirect3DDevice failed";
        auto interop_device = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        step = "FramePool CreateFreeThreaded failed";
        cap_frame_pool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(interop_device,
            winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, item_size);
        if (!cap_frame_pool_) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool CreateFreeThreaded returned no pool", method_);
            return false;
        }
        step = "FramePool FrameArrived registration failed";
        auto ready = std::make_shared<std::atomic_bool>(false);
        arrived_token_ = cap_frame_pool_.FrameArrived([ready](auto&&, auto&&) { ready->store(true); });
        frame_ready_ = std::move(ready);

        step = "FramePool CreateCaptureSession failed";
        cap_session_ = cap_frame_pool_.CreateCaptureSession(cap_item_);
        if (!cap_session_) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool CreateCaptureSession returned no session", method_);
            return false;
        }

        step = "FramePool capture session option query failed";
        try_disable_border();
        try_disable_cursor();
        try_include_secondary_windows();

        step = "FramePool StartCapture failed";
        cap_session_.StartCapture();
        last_capture_size_ = {item_size.Width, item_size.Height};
        return true;
    } catch (const winrt::hresult_error& e) {
        error_ = framepool_error(step, e.code());
        return false;
    }
}

void FramePoolScreencap::uninit()
{
    invalidate_session();
    native_sample_time_ = 0;
    if (cap_item_ && source_closed_) cap_item_.Closed(closed_token_);
    source_closed_.reset();
    if (cap_session_) {
        try {
            cap_session_.Close();
        }
        catch (const winrt::hresult_error& e) {
            LogWarn << "cap_session_.Close() failed" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
        }
        cap_session_ = nullptr;
    }

    if (cap_frame_pool_) {
        if (frame_ready_) { cap_frame_pool_.FrameArrived(arrived_token_); frame_ready_.reset(); }
        try {
            cap_frame_pool_.Close();
        }
        catch (const winrt::hresult_error& e) {
            LogWarn << "cap_frame_pool_.Close() failed" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
        }
        cap_frame_pool_ = nullptr;
    }

    readable_texture_ = nullptr;
    cap_item_ = nullptr;
    texture_desc_ = { 0 };
    last_capture_size_ = { };
    d3d_context_ = nullptr;
    d3d_device_ = nullptr;
}

bool FramePoolScreencap::check_and_handle_size_changed()
{
    if (!cap_item_) {
        return true;
    }

    if (!IsWindow(hwnd_)) {
        error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "FramePool window no longer exists", method_);
        uninit();
        return false;
    }

    winrt::Windows::Graphics::SizeInt32 current_size { };
    try {
        current_size = cap_item_.Size();
    }
    catch (const winrt::hresult_error& e) {
        LogError << "Failed to get capture item size" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
        error_ = framepool_error("FramePool item size query failed", e.code());
        uninit();
        return false;
    }
    if (current_size.Width <= 0 || current_size.Height <= 0) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "FramePool capture item resized to an invalid size", method_);
        uninit();
        return false;
    }
    if (current_size.Width == last_capture_size_.first && current_size.Height == last_capture_size_.second) {
        return true;
    }

    LogInfo << "Window size changed, recreating frame pool" << VAR(current_size.Width) << VAR(current_size.Height)
            << VAR(last_capture_size_.first) << VAR(last_capture_size_.second);

    // 完全重新初始化以适应新的窗口大小
    uninit();
    if (!init()) {
        uninit();
        return false;
    }

    return true;
}

bool FramePoolScreencap::init_texture(winrt::com_ptr<ID3D11Texture2D> raw_texture)
{
    LogFunc;

    if (!d3d_device_ || !raw_texture) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool staging requires a D3D11 device and source texture", method_);
        return false;
    }

    raw_texture->GetDesc(&texture_desc_);

    texture_desc_.BindFlags = 0;
    texture_desc_.MiscFlags = 0;
    texture_desc_.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
    texture_desc_.Usage = D3D11_USAGE_STAGING;

    HRESULT ret = d3d_device_->CreateTexture2D(&texture_desc_, NULL, readable_texture_.put());
    if (FAILED(ret)) {
        LogError << "CreateTexture2D failed" << VAR(ret);
        error_ = framepool_error("FramePool CreateTexture2D failed for staging", ret);
        return false;
    }
    if (!readable_texture_) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "FramePool CreateTexture2D returned no staging texture", method_);
        return false;
    }

    return true;
}

void FramePoolScreencap::try_disable_border()
{
    LogFunc;

    using namespace winrt::Windows::Foundation::Metadata;
    using namespace winrt::Windows::Graphics::Capture;

    // GraphicsCaptureAccess 和 IsBorderRequired 在 UniversalApiContract v10.0 (Windows 10 2004) 引入
    if (!ApiInformation::IsApiContractPresent(L"Windows.Foundation.UniversalApiContract", 10)) {
        LogInfo << "UniversalApiContract v10 not present, border toggle not supported";
        return;
    }

    if (!ApiInformation::IsTypePresent(L"Windows.Graphics.Capture.GraphicsCaptureAccess")) {
        LogInfo << "GraphicsCaptureAccess not present, border toggle not supported";
        return;
    }

    if (!ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired")) {
        LogInfo << "IsBorderRequired property not supported on this system";
        return;
    }

    try {
        auto op = GraphicsCaptureAccess::RequestAccessAsync(GraphicsCaptureAccessKind::Borderless);
        auto status = op.wait_for(std::chrono::seconds(5));
        if (status != winrt::Windows::Foundation::AsyncStatus::Completed) {
            LogWarn << "RequestAccessAsync did not complete in time";
            return;
        }

        auto access_result = op.GetResults();
        if (access_result != winrt::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus::Allowed) {
            LogWarn << "Borderless capture access not granted:" << static_cast<int>(access_result);
            return;
        }

        cap_session_.IsBorderRequired(false);
        LogInfo << "Capture border disabled successfully";
    }
    catch (const winrt::hresult_error& e) {
        LogWarn << "Failed to disable capture border" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
    }
}

void FramePoolScreencap::try_disable_cursor()
{
    LogFunc;

    using namespace winrt::Windows::Foundation::Metadata;

    if (!ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsCursorCaptureEnabled")) {
        LogInfo << "IsCursorCaptureEnabled property not supported on this system";
        return;
    }

    try {
        cap_session_.IsCursorCaptureEnabled(false);
        LogInfo << "Cursor capture disabled successfully";
    }
    catch (const winrt::hresult_error& e) {
        LogWarn << "Failed to disable cursor capture" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
    }
}

void FramePoolScreencap::try_include_secondary_windows()
{
    LogFunc;

    using namespace winrt::Windows::Foundation::Metadata;

    if (!ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IncludeSecondaryWindows")) {
        LogInfo << "IncludeSecondaryWindows property not supported on this system";
        return;
    }

    try {
        cap_session_.IncludeSecondaryWindows(false);
        LogInfo << "Secondary windows capture enabled successfully";
    }
    catch (const winrt::hresult_error& e) {
        LogWarn << "Failed to enable secondary windows capture" << VAR(e.code()) << VAR(winrt::to_string(e.message()));
    }
}

MWS_NS_END

#endif // MWS_FRAMEPOOL_AVAILABLE
