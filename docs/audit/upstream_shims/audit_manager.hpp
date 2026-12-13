#pragma once
#include "Base/UnitBase.h"
#include <chrono>
#include <memory>
#include <unordered_map>
#include "MaaUtils/Time.hpp"

namespace upstream_audit {
class Win32ControlUnitMgr {
public:
    enum class ScreencapMethod { UnknownYet, GDI, FramePool, DXGI_DesktopDup, DXGI_DesktopDup_Window, PrintWindow, ScreenDC };
    std::shared_ptr<ScreencapBase> speed_test(const std::unordered_map<ScreencapMethod, std::shared_ptr<ScreencapBase>>& units) const;
};
}
