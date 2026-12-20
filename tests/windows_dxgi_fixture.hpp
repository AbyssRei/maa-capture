#pragma once
#include "maa-capture/ScreencapBase.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/Windows/ForegroundUtils.h"
#include "maa-capture/Windows/HwndUtils.hpp"
#include "maa-capture/Windows/SafeDXGI.hpp"
#include <climits>
#include <cstdio>
#include <cstring>

// Replace native calls, not capture or cropping logic, and never touch the desktop.
namespace {
constexpr uintptr_t monitor_id = 1, secondary_monitor_id = 3;
const HMONITOR monitor = reinterpret_cast<HMONITOR>(monitor_id);
const HMONITOR secondary_monitor = reinterpret_cast<HMONITOR>(secondary_monitor_id);
constexpr auto window_id = 2u;
constexpr unsigned alpha_channel = 3;
constexpr unsigned char transparent_alpha = 0, opaque_alpha = 255;
constexpr int64_t mouse_update_ticks = 123;
constexpr unsigned char first_pixel_blue = 9, offset_pixel_blue = 2;

enum class Failure { none, factory, second_factory, adapters, outputs, empty, describe, output_interface,
                     resolved_description, device, duplicate, acquire, access_lost, query, staging, map, map_device_lost };

enum class WindowInput { valid, valid_offset, roi_multiline, client_query, client_origin, origin_without_error, output_query,
                         empty_client, empty_output, outside_frame, extreme_origin, no_handle };
constexpr RECT secondary_output_rect {10, 4, 12, 5};
constexpr POINT secondary_client_origin {11, 4};

struct OutputState {
    HMONITOR handle = monitor;
    int acquisitions = 0, released_frames = 0, released_resources = 0, released_textures = 0;
    int maps = 0, unmaps = 0, duplications = 0, released_duplications = 0, output_descriptions = 0;
    BOOL masked = FALSE;
    bool discard_first = false;
    int64_t present_ticks = 0;
    // ROI fixture: 4x2 BGRA with four padding bytes at the end of each GPU row.
    unsigned char pixel[40] {first_pixel_blue, 27, 81, opaque_alpha, offset_pixel_blue, 4, 8, opaque_alpha};
};
// Keep the legacy single-output controls on state; adding B must not relabel A.
struct State : OutputState {
    Failure fail = Failure::none;
    WindowInput window = WindowInput::valid;
    int factories = 0, devices = 0, released_devices = 0, released_contexts = 0;
    int client_queries = 0, origin_queries = 0;
    DWORD last_error = ERROR_SUCCESS;
    HMONITOR window_monitor = monitor;
    bool two_outputs = false, reverse_outputs = false;
    OutputState secondary {secondary_monitor};
} state;

RECT output_rect(const OutputState& output) {
    if (output.handle == secondary_monitor) return secondary_output_rect;
    if (state.two_outputs || state.window == WindowInput::valid_offset) return {-5, -3, -3, -2};
    if (state.window == WindowInput::roi_multiline) return {-5, -3, -1, -1};
    return {0, 0, 1, 1};
}
struct Texture {
    OutputState& output;
    unsigned char staged_pixels[sizeof(OutputState::pixel)] {};
    void GetDesc(D3D11_TEXTURE2D_DESC* desc) {
        *desc = {};
        const auto rect = output_rect(output);
        desc->Width = rect.right - rect.left;
        desc->Height = rect.bottom - rect.top;
    }
    void Release() { ++output.released_textures; }
};
struct Context {
    void CopyResource(Texture* dst, Texture* src) {
        std::memcpy(dst->staged_pixels, src->output.pixel, sizeof(dst->staged_pixels));
    }
    HRESULT Map(Texture* texture, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
        ++texture->output.maps;
        if (state.fail == Failure::map) return E_FAIL;
        if (state.fail == Failure::map_device_lost) return DXGI_ERROR_DEVICE_RESET;
        out->pData = texture->staged_pixels;
        out->RowPitch = state.window == WindowInput::roi_multiline ? 20 : 8;
        return S_OK;
    }
    void Unmap(Texture* texture, UINT) { ++texture->output.unmaps; }
    void Release() { ++state.released_contexts; }
};
struct Device {
    Texture* staging = nullptr;
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, Texture** out) {
        if (state.fail == Failure::staging) return E_OUTOFMEMORY;
        if (!staging) return E_FAIL;
        *out = staging;
        return S_OK;
    }
    HRESULT GetDeviceRemovedReason() { return S_OK; }
    void Release() { ++state.released_devices; }
};
struct Resource {
    OutputState& output;
    Texture texture {output};
    HRESULT QueryInterface(int, void** out) {
        if (state.fail == Failure::query) return E_NOINTERFACE;
        *out = &texture;
        return S_OK;
    }
    void Release() { ++output.released_resources; }
};
struct Duplication {
    OutputState& output;
    Resource resource {output};
    HRESULT AcquireNextFrame(UINT, DXGI_OUTDUPL_FRAME_INFO* info, Resource** out) {
        ++output.acquisitions;
        const bool discard = output.discard_first && output.acquisitions == 1;
        info->ProtectedContentMaskedOut = discard ? !output.masked : output.masked;
        if (output.discard_first) output.pixel[alpha_channel] = discard ? transparent_alpha : opaque_alpha;
        info->LastPresentTime.QuadPart = output.present_ticks;
        info->LastMouseUpdateTime.QuadPart = mouse_update_ticks;
        if (state.fail == Failure::acquire) return DXGI_ERROR_DEVICE_REMOVED;
        if (state.fail == Failure::access_lost) return DXGI_ERROR_ACCESS_LOST;
        *out = &resource;
        return S_OK;
    }
    HRESULT ReleaseFrame() { ++output.released_frames; return S_OK; }
    void Release() { ++output.released_duplications; }
};
void describe(const OutputState& output, DXGI_OUTPUT_DESC* out) {
    *out = {};
    out->Monitor = output.handle;
    out->AttachedToDesktop = TRUE;
    out->Rotation = DXGI_MODE_ROTATION_IDENTITY;
    out->DesktopCoordinates = output_rect(output);
}
struct Output1 {
    OutputState& output;
    Duplication duplication {output};
    Texture staging {output};
    HRESULT GetDesc(DXGI_OUTPUT_DESC* out) {
        ++output.output_descriptions;
        if (state.fail == Failure::resolved_description) return E_FAIL;
        if (output.output_descriptions == 2 && state.window == WindowInput::output_query) return DXGI_ERROR_ACCESS_LOST;
        describe(output, out);
        if (output.output_descriptions == 2 && state.window == WindowInput::empty_output) out->DesktopCoordinates.right = 0;
        return S_OK;
    }
    HRESULT DuplicateOutput(Device* device, Duplication** out) {
        if (state.fail == Failure::duplicate) return E_ACCESSDENIED;
        ++output.duplications;
        device->staging = &staging;
        *out = &duplication;
        return S_OK;
    }
    void Release() {}
};
struct Output {
    OutputState& data;
    Output1 output {data};
    HRESULT GetDesc(DXGI_OUTPUT_DESC* out) {
        if (state.fail == Failure::describe) return E_FAIL;
        describe(data, out);
        return S_OK;
    }
    HRESULT QueryInterface(int, void** out) {
        if (state.fail == Failure::output_interface) return E_NOINTERFACE;
        *out = &output;
        return S_OK;
    }
    void Release() {}
};
struct Adapter {
    Output primary {state}, secondary {state.secondary};
    HRESULT EnumOutputs(UINT index, Output** out) {
        if (state.fail == Failure::outputs) return E_FAIL;
        if (state.fail == Failure::empty || index >= (state.two_outputs ? 2u : 1u)) return DXGI_ERROR_NOT_FOUND;
        const bool secondary_first = state.two_outputs && state.reverse_outputs;
        *out = (index == 0) != secondary_first ? &primary : &secondary;
        return S_OK;
    }
    void Release() {}
};
struct Factory {
    Adapter adapter;
    HRESULT EnumAdapters(UINT index, Adapter** out) {
        if (state.fail == Failure::adapters) return E_FAIL;
        if (index) return DXGI_ERROR_NOT_FOUND;
        *out = &adapter;
        return S_OK;
    }
    void Release() {}
};
HRESULT create_factory(int, void** out) {
    ++state.factories;
    if (state.fail == Failure::factory || (state.fail == Failure::second_factory && state.factories == 2)) return E_OUTOFMEMORY;
    static Factory factory;
    *out = &factory;
    return S_OK;
}
HRESULT create_device(Adapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
                      Device** device, D3D_FEATURE_LEVEL*, Context** context) {
    if (state.fail == Failure::device) return DXGI_ERROR_UNSUPPORTED;
    static Device d;
    static Context ctx;
    ++state.devices;
    d.staging = nullptr;
    *device = &d;
    *context = &ctx;
    return S_OK;
}

bool ensure_foreground(HWND) { return true; }
DWORD read_native_error() { return state.last_error; }
void write_native_error(DWORD code) { state.last_error = code; }
BOOL get_client_rect(HWND, RECT* out) {
    ++state.client_queries;
    if (state.window == WindowInput::client_query) {
        state.last_error = ERROR_INVALID_WINDOW_HANDLE;
        return FALSE;
    }
    *out = state.window == WindowInput::roi_multiline ? RECT {0, 0, 2, 2} :
        RECT {0, 0, state.window == WindowInput::empty_client ? 0 : 1, 1};
    // Model a successful API leaving an unrelated nonzero last-error behind.
    state.last_error = ERROR_BUSY;
    return TRUE;
}
BOOL client_to_screen(HWND, POINT* out) {
    ++state.origin_queries;
    if (state.window == WindowInput::client_origin) {
        state.last_error = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    if (state.window == WindowInput::origin_without_error) return FALSE;
    if (state.window == WindowInput::outside_frame) out->x = 1;
    if (state.window == WindowInput::extreme_origin) out->x = LONG_MAX;
    if (state.window == WindowInput::valid_offset || state.window == WindowInput::roi_multiline) {
        *out = state.window_monitor == secondary_monitor ? secondary_client_origin : POINT {-4, -3};
    }
    return TRUE;
}
}

#define ID3D11Texture2D Texture
#define ID3D11Device Device
#define ID3D11DeviceContext Context
#define IDXGIResource Resource
#define IDXGIOutputDuplication Duplication
#define IDXGIOutput1 Output1
#define IDXGIOutput Output
#define IDXGIAdapter Adapter
#define IDXGIFactory1 Factory
#define CreateDXGIFactory1 create_factory
#define D3D11CreateDevice create_device
#define __uuidof(type) 0
#include "../source/Windows/DesktopDupScreencap.cpp"
#define ensure_foreground_with_cooldown ensure_foreground
#define GetClientRect get_client_rect
#define ClientToScreen client_to_screen
#define GetLastError read_native_error
#define SetLastError write_native_error
#include "../source/Windows/DesktopDupWindowScreencap.cpp"
#undef SetLastError
#undef GetLastError
#undef ClientToScreen
#undef GetClientRect
#undef ensure_foreground_with_cooldown
#undef __uuidof
#undef D3D11CreateDevice
#undef CreateDXGIFactory1
#undef IDXGIFactory1
#undef IDXGIAdapter
#undef IDXGIOutput
#undef IDXGIOutput1
#undef IDXGIOutputDuplication
#undef IDXGIResource
#undef ID3D11DeviceContext
#undef ID3D11Device
#undef ID3D11Texture2D
