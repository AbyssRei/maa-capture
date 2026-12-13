#pragma once
#include "Common/Conf.h"
#include <chrono>
MAA_CTRL_UNIT_NS_BEGIN
// Same default and conversion as fixed MaaUtils Time.hpp, not the original header.
template <typename duration_t = std::chrono::milliseconds>
inline duration_t duration_since(const std::chrono::steady_clock::time_point& start_time) {
    return std::chrono::duration_cast<duration_t>(std::chrono::steady_clock::now() - start_time);
}
MAA_CTRL_UNIT_NS_END
