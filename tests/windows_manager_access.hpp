#pragma once
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/DesktopDupScreencap.h"
#include "maa-capture/Windows/DesktopDupWindowScreencap.h"
#include "maa-capture/Windows/GdiScreencap.h"
#include "maa-capture/Windows/FramePoolWithPseudoMinimizeScreencap.h"
#include "maa-capture/Windows/PrintWindowWithPseudoMinimizeScreencap.h"
#include "maa-capture/Windows/ScreenDCScreencap.h"
#include <typeinfo>

namespace mws {
struct ScreencapMgrTestAccess {
    static auto& build_and_access_units(ScreencapMgr& manager) {
        manager.build_builtin_units();
        return manager.units_;
    }
    static bool cleanup_failed(const ScreencapMgr& manager) { return manager.cleanup_failed_; }
};
// Independent names and concrete types: a non-null unit under the right key is insufficient.
inline bool factory_matches(uint64_t bit, std::string_view name, const ScreencapBase& unit) {
    switch (bit) {
    case Method_GDI: return name == "GDI" && typeid(unit) == typeid(GdiScreencap);
    case Method_FramePool: return name == "FramePool" && typeid(unit) == typeid(FramePoolWithPseudoMinimizeScreencap);
    case Method_DXGI_DesktopDup: return name == "DXGI_DesktopDup" && typeid(unit) == typeid(DesktopDupScreencap);
    case Method_DXGI_DesktopDup_Window: return name == "DXGI_DesktopDup_Window" && typeid(unit) == typeid(DesktopDupWindowScreencap);
    case Method_PrintWindow: return name == "PrintWindow" && typeid(unit) == typeid(PrintWindowWithPseudoMinimizeScreencap);
    case Method_ScreenDC: return name == "ScreenDC" && typeid(unit) == typeid(ScreenDCScreencap);
    default: return false;
    }
}
}
