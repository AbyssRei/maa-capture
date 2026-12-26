#include "maa-capture/Windows/ScreenDCScreencap.h"

#include "GdiBitmap.hpp"
#include "maa-capture/Windows/ForegroundUtils.h"
#include "maa-capture/Windows/HwndUtils.hpp"
#include "maa-capture/Logger.h"

MWS_NS_BEGIN

std::optional<Image> ScreenDCScreencap::capture_image()
{
    if (!hwnd_) {
        LogError << "hwnd_ is nullptr";
        return std::nullopt;
    }

    if (!ensure_foreground_with_cooldown(hwnd_)) {
        LogWarn << "Failed to ensure foreground window before screencap";
    }



    // 获取窗口客户区相对于屏幕（虚拟桌面）的坐标
    RECT window_rect = { 0 };
    if (!GetWindowRect(hwnd_, &window_rect)) {
        LogError << "GetWindowRect failed, error code: " << GetLastError();
        return std::nullopt;
    }

    // 获取客户区大小
    RECT client_rect = { 0 };
    if (!GetClientRect(hwnd_, &client_rect)) {
        LogError << "GetClientRect failed, error code: " << GetLastError();
        return std::nullopt;
    }

    // 计算客户区在屏幕上的位置
    POINT client_top_left = { client_rect.left, client_rect.top };
    if (!ClientToScreen(hwnd_, &client_top_left)) {
        LogError << "ClientToScreen failed, error code: " << GetLastError();
        return std::nullopt;
    }

    int width = client_rect.right - client_rect.left;
    int height = client_rect.bottom - client_rect.top;

    if (width <= 0 || height <= 0) {
        LogError << "Invalid window size" << VAR(width) << VAR(height);
        return std::nullopt;
    }

    // 获取屏幕DC
    HDC screen_dc = GetDC(nullptr);
    if (!screen_dc) {
        LogError << "GetDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    OnScopeLeave([&]() { ReleaseDC(nullptr, screen_dc); });
    detail::GdiBitmap capture;
    capture.dc = CreateCompatibleDC(screen_dc);
    if (!capture.dc) {
        LogError << "CreateCompatibleDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    capture.bitmap = CreateCompatibleBitmap(screen_dc, width, height);
    if (!capture.bitmap) {
        LogError << "CreateCompatibleBitmap failed, error code: " << GetLastError();
        return std::nullopt;
    }

    if (!capture.select(error_, method_)) return std::nullopt;

    // 从屏幕DC复制客户区内容
    if (!BitBlt(capture.dc, 0, 0, width, height, screen_dc, client_top_left.x, client_top_left.y, SRCCOPY)) {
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