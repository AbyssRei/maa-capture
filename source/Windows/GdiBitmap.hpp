#pragma once

#include "maa-capture/CaptureTypes.hpp"
#include "maa-capture/Logger.h"
#include "maa-capture/Windows/SafeWindows.hpp"

namespace mws::detail {

class GdiBitmap {
public:
    GdiBitmap() = default;
    GdiBitmap(const GdiBitmap&) = delete;
    GdiBitmap& operator=(const GdiBitmap&) = delete;

    ~GdiBitmap() {
        // If restoration still fails, destroy the memory DC before deleting its bitmap.
        if (previous_ && !restore() && !close_dc()) return;
        if (bitmap && !DeleteObject(bitmap)) LogWarn << "DeleteObject failed for capture bitmap";
        close_dc();
    }

    bool select(MaaWSError& error, uint64_t method) {
        SetLastError(ERROR_SUCCESS);
        const auto previous = SelectObject(dc, bitmap);
        if (!previous || previous == HGDI_ERROR) {
            error = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Cannot select capture bitmap", method, GetLastError(), "Win32");
            return false;
        }
        previous_ = previous;
        return true;
    }

    bool deselect(MaaWSError& error, uint64_t method) {
        if (restore()) return true;
        error = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "Cannot deselect capture bitmap before readback", method, GetLastError(), "Win32");
        return false;
    }

    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;

private:
    bool restore() {
        SetLastError(ERROR_SUCCESS);
        const auto selected = SelectObject(dc, previous_);
        if (!selected || selected == HGDI_ERROR) return false;
        previous_ = nullptr;
        return true;
    }

    bool close_dc() {
        if (!dc) return true;
        if (!DeleteDC(dc)) {
            LogWarn << "DeleteDC failed for capture memory DC";
            return false;
        }
        dc = nullptr;
        previous_ = nullptr;
        return true;
    }

    HGDIOBJ previous_ = nullptr;
};

}
