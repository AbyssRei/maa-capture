#pragma once
#include "CaptureTypes.hpp"
#include <atomic>
#include <chrono>
#include <memory>
#include <limits>
#include <optional>

namespace mws {
#ifdef MWS_TEST_LIBRARY_CLOCK
uint64_t capture_clock_ns();
#else
inline uint64_t capture_clock_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
#endif
// Independently owned signal. Only cancellation requests are concurrent-safe;
// the Manager and its providers still have one serial host caller.
class CaptureCancellation {
public:
    bool request() { return request_after_load([] {}); }
private:
    friend class ScreencapMgr;
    friend struct CaptureOperation;
    friend struct CaptureCancellationTestAccess;
    template<class OnLoad>
    bool request_after_load(OnLoad on_load) {
        auto value = state_.load();
        const auto epoch = value & ~uint64_t{1};
        on_load();
        // A failed CAS reloads the state; it must not retarget the request.
        while (epoch && (value & ~uint64_t{1}) == epoch) {
            if (state_.compare_exchange_weak(value, value | 1)) return true;
        }
        return false;
    }
    std::atomic<uint64_t> state_ {0};
};
namespace detail {
#if defined(_WIN32)
inline constexpr uint64_t native_age_methods = MAA_WS_METHOD_DXGI_DESKTOP_DUP | MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW
#if MWS_FRAMEPOOL_AVAILABLE
    | MAA_WS_METHOD_FRAMEPOOL
#endif
    ;
uint64_t qpc_now_ns() noexcept;
#else
inline constexpr uint64_t native_age_methods = 0;
inline uint64_t qpc_now_ns() noexcept { return 0; }
#endif
}
struct CaptureOperation {
    const uint64_t started_ns = capture_clock_ns();
    uint64_t deadline_ns = UINT64_MAX, epoch = 0, policy_flags = 0, max_sample_age_ns = 0;
    uint32_t stage = MAA_WS_STAGE_CAPTURE;
    std::shared_ptr<CaptureCancellation> cancellation;
    uint64_t max_native_sample_age_ns = 0;
    uint64_t (*native_now_ns)() = detail::qpc_now_ns;
    // A strict retry must not replay the same sample that Manager just rejected.
    struct SampleIdentity {
        uint64_t method, session_id, sample_id;
        static SampleIdentity of(const CaptureFrame& frame) {
            return {frame.source.method, frame.sample.session_id, frame.sample.sample_id};
        }
        bool operator==(const SampleIdentity&) const = default;
    };
    std::optional<SampleIdentity> rejected_pending_sample;
    void limit(uint64_t duration) {
        if (duration) deadline_ns = std::min(deadline_ns, duration > UINT64_MAX - started_ns ? UINT64_MAX : started_ns + duration);
    }
    bool check(MaaWSError& error, uint64_t method = 0) const {
        if (cancellation && cancellation->state_.load() == (epoch | 1)) {
            error = capture_error(MAA_WS_CANCELLED, stage, "Capture operation cancelled", method); return false;
        }
        if (capture_clock_ns() >= deadline_ns) {
            error = capture_error(MAA_WS_DEADLINE_EXCEEDED, stage, "Capture operation deadline exceeded", method); return false;
        }
        return true;
    }
    uint32_t poll_ms(uint32_t maximum = 20) const {
        const auto now = capture_clock_ns();
        if (now >= deadline_ns) return 0;
        return uint32_t(std::min<uint64_t>(maximum, (deadline_ns - now) / 1000000 + ((deadline_ns - now) % 1000000 != 0)));
    }
    bool accepts_native_time(uint64_t native, uint64_t current, uint64_t method, MaaWSError& error) const {
        if (!current || native > current) {
            error = capture_error(MAA_WS_STALE_FRAME, stage,
                                  current ? "Native sample time is in the future" : "Native clock is unavailable", method);
            return false;
        }
        if (current - native > max_native_sample_age_ns) {
            error = capture_error(MAA_WS_STALE_FRAME, stage, "Native sample is too old", method);
            return false;
        }
        return true;
    }
    bool accepts(const CaptureFrame& frame, MaaWSError& error) const {
        if (!check(error, frame.source.method)) return false;
        if (max_native_sample_age_ns) {
            const auto method = frame.source.method;
            const auto native = frame.sample.native_sampled_at_ns;
            if (!(method & detail::native_age_methods) || (method & (method - 1)) ||
                frame.sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC || !native) {
                error = capture_error(MAA_WS_STALE_FRAME, stage, "Native sample time is missing or incomparable", method);
                return false;
            }
            // QPC and the library steady clock are independent domains. Never
            // compare timestamps between them, even when their values coincide.
            const auto current = native_now_ns();
            if (!check(error, method)) return false;
            if (!accepts_native_time(native, current, method, error)) return false;
        }
        if (!(policy_flags & MAA_WS_POLICY_FRESH_ONLY) && !max_sample_age_ns) return true;
        const auto sampled = frame.sample.sampled_at_ns;
        if (!sampled) { error = capture_error(MAA_WS_UNSUPPORTED_OPTION, stage, "Native sample age is unknown", frame.source.method); return false; }
        const auto now = capture_clock_ns();
        if (sampled > now || ((policy_flags & MAA_WS_POLICY_FRESH_ONLY) &&
            ((frame.sample.flags & MAA_WS_SAMPLE_REUSED) || sampled < started_ns)) ||
            (max_sample_age_ns && now - sampled > max_sample_age_ns)) {
            error = capture_error(MAA_WS_STALE_FRAME, stage, "Frame does not satisfy sampling freshness policy", frame.source.method); return false;
        }
        return true;
    }
};
}
