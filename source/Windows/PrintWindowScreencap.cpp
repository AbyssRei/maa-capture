#include "maa-capture/Windows/PrintWindowScreencap.h"

#include "GdiBitmap.hpp"
#include "maa-capture/Windows/HwndUtils.hpp"
#include "maa-capture/Logger.h"

MWS_NS_BEGIN

std::optional<Image> PrintWindowScreencap::capture_image()
{
    if (!hwnd_) {
        LogError << "hwnd_ is nullptr";
        return std::nullopt;
    }

    return capture_window(hwnd_);
}

std::optional<Image> PrintWindowScreencap::capture_window(HWND capture_hwnd)
{
    if (!capture_hwnd || !IsWindow(capture_hwnd)) {
        LogError << "Invalid capture window" << VAR(capture_hwnd);
        return std::nullopt;
    }

    // 确定要捕获的区域大小
    // 使用PW_CLIENTONLY标志，只获取客户端区域（不含窗口边框）
    RECT rect = { 0 };
    if (!GetClientRect(capture_hwnd, &rect)) {
        LogError << "GetClientRect failed, error code: " << GetLastError();
        return std::nullopt;
    }

    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;

    if (width <= 0 || height <= 0) {
        LogError << "Invalid window size" << VAR(width) << VAR(height);
        return std::nullopt;
    }

    // 创建与窗口兼容的 DC
    HDC hdc = GetDC(capture_hwnd);
    if (!hdc) {
        LogError << "GetDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    OnScopeLeave([&]() { ReleaseDC(capture_hwnd, hdc); });
    detail::GdiBitmap capture;
    capture.dc = CreateCompatibleDC(hdc);
    if (!capture.dc) {
        LogError << "CreateCompatibleDC failed, error code: " << GetLastError();
        return std::nullopt;
    }

    capture.bitmap = CreateCompatibleBitmap(hdc, width, height);
    if (!capture.bitmap) {
        LogError << "CreateCompatibleBitmap failed, error code: " << GetLastError();
        return std::nullopt;
    }

    if (!capture.select(error_, method_)) return std::nullopt;

    // 使用PrintWindow捕获窗口内容
    // 使用PW_CLIENTONLY | PW_RENDERFULLCONTENT标志:
    // - PW_CLIENTONLY (0x1): 只获取客户端区域
    // - PW_RENDERFULLCONTENT (0x2): 捕获非最小化后台窗口
    constexpr UINT nFlags = PW_CLIENTONLY | PW_RENDERFULLCONTENT;
    if (!PrintWindow(capture_hwnd, capture.dc, nFlags)) {
        LogError << "PrintWindow failed, error code: " << GetLastError();
        return std::nullopt;
    }

    // 使用 GetDIBits 将位图一致转换为 32bpp BGRA
    BITMAPINFO bmi = { };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    if (!capture.deselect(error_, method_)) return std::nullopt;
    Image mat(height, width, 4);
    if (GetDIBits(capture.dc, capture.bitmap, 0, height, mat.data, &bmi, DIB_RGB_COLORS) != height) {
        LogError << "GetDIBits failed, error code: " << GetLastError();
        return std::nullopt;
    }

    return bgra_to_bgr(mat);
}

MWS_NS_END