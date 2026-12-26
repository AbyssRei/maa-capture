#include "maa-capture/Windows/DesktopDupWindowScreencap.h"

#include "maa-capture/Windows/ForegroundUtils.h"
#include "maa-capture/Logger.h"

MWS_NS_BEGIN

std::optional<Image> DesktopDupWindowScreencap::capture_image()
{
    if (!hwnd_) {
        error_ = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "DXGI window capture has no window handle", method_);
        return std::nullopt;
    }

    if (!ensure_foreground_with_cooldown(hwnd_)) {
        LogWarn << "Failed to ensure foreground window before screencap";
    }

    auto image = DesktopDupScreencap::capture_image();
    if (!image) return std::nullopt;

    RECT client_rect {};
    SetLastError(ERROR_SUCCESS);
    if (!GetClientRect(hwnd_, &client_rect)) {
        const auto native = GetLastError();
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "GetClientRect failed for DXGI crop", method_, native, native ? "Win32" : "");
        return std::nullopt;
    }
    const auto width = int64_t(client_rect.right) - client_rect.left;
    const auto height = int64_t(client_rect.bottom) - client_rect.top;
    if (width <= 0 || height <= 0) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "DXGI window has an empty or invalid client area", method_);
        return std::nullopt;
    }

    POINT origin { client_rect.left, client_rect.top };
    SetLastError(ERROR_SUCCESS);
    if (!ClientToScreen(hwnd_, &origin)) {
        const auto native = GetLastError();
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "ClientToScreen failed for DXGI crop", method_, native, native ? "Win32" : "");
        return std::nullopt;
    }

    if (!dxgi_output_) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "DXGI window crop requires a selected output", method_);
        return std::nullopt;
    }
    DXGI_OUTPUT_DESC output_desc {};
    const auto hr = dxgi_output_->GetDesc(&output_desc);
    if (FAILED(hr)) {
        error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "IDXGIOutput1::GetDesc failed for DXGI crop", method_, hr, "HRESULT");
        return std::nullopt;
    }
    const auto& output = output_desc.DesktopCoordinates;
    if (output.right <= output.left || output.bottom <= output.top) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "DXGI crop has empty or invalid output bounds", method_);
        return std::nullopt;
    }

    // Virtual-desktop coordinates may be negative. Validate in 64 bits before narrowing to an image ROI.
    const auto x = int64_t(origin.x) - output.left;
    const auto y = int64_t(origin.y) - output.top;
    if (x < 0 || y < 0 || x + width > image->cols || y + height > image->rows) {
        error_ = capture_error(MAA_WS_UNSUPPORTED_GEOMETRY, MAA_WS_STAGE_CAPTURE, "DXGI window crop is outside the captured image", method_);
        return std::nullopt;
    }
    // A view keeps the desktop stride, exposing pixels outside the window between rows.
    return image->roi(int(x), int(y), int(width), int(height)).clone();
}

MWS_NS_END