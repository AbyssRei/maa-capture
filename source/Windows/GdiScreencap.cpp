#include "maa-capture/Windows/GdiScreencap.h"

#include "GdiBitmap.hpp"
#include "maa-capture/Windows/HwndUtils.hpp"
#include "maa-capture/Logger.h"

MWS_NS_BEGIN

std::optional<Image> GdiScreencap::capture_image()
{
    if (!hwnd_) {
        LogError << "hwnd_ is nullptr";
        return std::nullopt;
    }

    HDC hdc = GetDC(hwnd_);
    if (!hdc) {
        LogError << "GetDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    OnScopeLeave([&]() { ReleaseDC(hwnd_, hdc); });
    detail::GdiBitmap capture;
    capture.dc = CreateCompatibleDC(hdc);
    if (!capture.dc) {
        LogError << "CreateCompatibleDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    auto [width, height] = window_size(hwnd_);
    if (width <= 0 || height <= 0) {
        LogError << "Invalid window size" << VAR(width) << VAR(height);
        return std::nullopt;
    }

    capture.bitmap = CreateCompatibleBitmap(hdc, width, height);
    if (!capture.bitmap) {
        LogError << "CreateCompatibleBitmap failed, error code: " << GetLastError();
        return std::nullopt;
    }

    if (!capture.select(error_, method_)) return std::nullopt;

    if (!BitBlt(capture.dc, 0, 0, width, height, hdc, 0, 0, SRCCOPY)) {
        LogError << "BitBlt failed, error code: " << GetLastError();
        return std::nullopt;
    }

    // Read a top-down 32-bit DIB. DDB storage order/format is not an image contract.
    if (!capture.deselect(error_, method_)) return std::nullopt;
    BITMAPINFO bmi {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    Image mat(height, width, 4);
    if (GetDIBits(capture.dc, capture.bitmap, 0, height, mat.data, &bmi, DIB_RGB_COLORS) != height) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "GetDIBits failed", method_, GetLastError(), "Win32");
        return std::nullopt;
    }

    return bgra_to_bgr(mat);
}

MWS_NS_END