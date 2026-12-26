#pragma once
#include "maa-capture/CaptureTypes.hpp"

namespace mws {
inline void stable_source(const CaptureTarget& target, MaaWSFrameInfo& info) {
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = target.type;
    const bool monitor = target.type == MAA_WS_TARGET_MONITOR;
    info.native_id = monitor ? 101 : target.window_id;
    info.process_id = target.process_id;
    info.scope = monitor ? MAA_WS_SCOPE_SCREEN : MAA_WS_SCOPE_WINDOW;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.pixel_width = info.pixel_height = 2;
    info.desktop_rect = {0,0,2,2};
    info.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY;
    copy_text(info.source_key,monitor ? "offline" : "stable");
}
}
