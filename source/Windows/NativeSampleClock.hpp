#pragma once

#include <cstdint>
#include <limits>

namespace mws::detail {

inline constexpr uint64_t native_counter_to_ns(int64_t ticks, int64_t frequency) noexcept {
    if (ticks <= 0 || frequency <= 0) return 0;
    constexpr uint64_t ns_per_second = 1'000'000'000;
    constexpr auto limit = std::numeric_limits<uint64_t>::max();
    const auto counter = static_cast<uint64_t>(ticks);
    const auto rate = static_cast<uint64_t>(frequency);
    const auto seconds = counter / rate;
    const auto remainder = counter % rate;
    if (seconds > limit / ns_per_second || remainder > limit / ns_per_second) return 0;
    const auto whole = seconds * ns_per_second;
    const auto fraction = remainder * ns_per_second / rate;
    return fraction <= limit - whole ? whole + fraction : 0;
}

} // namespace mws::detail