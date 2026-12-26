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
const HMONITOR monitor = reinterpret_cast<HMONITOR>(1);
constexpr auto window_id = 2u;

enum class Failure { none, factory, second_factory, adapters, outputs, empty, describe, output_interface,
                     resolved_description, device, duplicate, acquire, access_lost, query, staging, map, map_device_lost };

enum class WindowInput { valid, valid_offset, roi_multiline, client_query, client_origin, origin_without_error, output_query,
                         empty_client, empty_output, outside_frame, extreme_origin, no_handle };
struct State {
    Failure fail = Failure::none;
    WindowInput window = WindowInput::valid;
    int factories = 0, acquisitions = 0, released_frames = 0, released_resources = 0, released_textures = 0;
    int maps = 0, unmaps = 0;
    int devices = 0, released_devices = 0, released_contexts = 0, duplications = 0, released_duplications = 0;
    int output_descriptions = 0, client_queries = 0, origin_queries = 0;
    DWORD last_error = ERROR_SUCCESS;
    int64_t present_ticks = 0;
    // ROI fixture: 4x2 BGRA with four padding bytes at the end of each GPU row.
    unsigned char pixel[40] {9, 27, 81, 255, 2, 4, 8, 255};
} state;

struct Texture {
    void GetDesc(D3D11_TEXTURE2D_DESC* desc) {
        *desc = {};
        desc->Width = state.window == WindowInput::roi_multiline ? 4 : state.window == WindowInput::valid_offset ? 2 : 1;
        desc->Height = state.window == WindowInput::roi_multiline ? 2 : 1;
    }
    void Release() { ++state.released_textures; }
};
struct Context {
    void CopyResource(Texture*, Texture*) {}
    HRESULT Map(Texture*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
        ++state.maps;
        if (state.fail == Failure::map) return E_FAIL;
        if (state.fail == Failure::map_device_lost) return DXGI_ERROR_DEVICE_RESET;
        out->pData = state.pixel;
        out->RowPitch = state.window == WindowInput::roi_multiline ? 20 : 8;
        return S_OK;
    }
    void Unmap(Texture*, UINT) { ++state.unmaps; }
    void Release() { ++state.released_contexts; }
};
struct Device {
    Texture staging;
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, Texture** out) {
        if (state.fail == Failure::staging) return E_OUTOFMEMORY;
        *out = &staging;
        return S_OK;
    }
    HRESULT GetDeviceRemovedReason() { return S_OK; }
    void Release() { ++state.released_devices; }
};
struct Resource {
    Texture texture;
    HRESULT QueryInterface(int, void** out) {
        if (state.fail == Failure::query) return E_NOINTERFACE;
        *out = &texture;
        return S_OK;
    }
    void Release() { ++state.released_resources; }
};
struct Duplication {
    Resource resource;
    HRESULT AcquireNextFrame(UINT, DXGI_OUTDUPL_FRAME_INFO* info, Resource** out) {
        ++state.acquisitions;
        info->LastPresentTime.QuadPart = state.present_ticks;
        info->LastMouseUpdateTime.QuadPart = 123;
        if (state.fail == Failure::acquire) return DXGI_ERROR_DEVICE_REMOVED;
        if (state.fail == Failure::access_lost) return DXGI_ERROR_ACCESS_LOST;
        *out = &resource;
        return S_OK;
    }
    HRESULT ReleaseFrame() { ++state.released_frames; return S_OK; }
    void Release() { ++state.released_duplications; }
};
void describe(DXGI_OUTPUT_DESC* out) {
    *out = {};
    out->Monitor = monitor;
    out->AttachedToDesktop = TRUE;
    out->Rotation = DXGI_MODE_ROTATION_IDENTITY;
    out->DesktopCoordinates = state.window == WindowInput::roi_multiline ? RECT {-5, -3, -1, -1} :
        state.window == WindowInput::valid_offset ? RECT {-5, -3, -3, -2} : RECT {0, 0, 1, 1};
}
struct Output1 {
    Duplication duplication;
    HRESULT GetDesc(DXGI_OUTPUT_DESC* out) {
        ++state.output_descriptions;
        if (state.fail == Failure::resolved_description) return E_FAIL;
        if (state.output_descriptions == 2 && state.window == WindowInput::output_query) return DXGI_ERROR_ACCESS_LOST;
        describe(out);
        if (state.output_descriptions == 2 && state.window == WindowInput::empty_output) out->DesktopCoordinates.right = 0;
        return S_OK;
    }
    HRESULT DuplicateOutput(Device*, Duplication** out) {
        if (state.fail == Failure::duplicate) return E_ACCESSDENIED;
        ++state.duplications;
        *out = &duplication;
        return S_OK;
    }
    void Release() {}
};
struct Output {
    Output1 output;
    HRESULT GetDesc(DXGI_OUTPUT_DESC* out) {
        if (state.fail == Failure::describe) return E_FAIL;
        describe(out);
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
    Output output;
    HRESULT EnumOutputs(UINT index, Output** out) {
        if (state.fail == Failure::outputs) return E_FAIL;
        if (index || state.fail == Failure::empty) return DXGI_ERROR_NOT_FOUND;
        *out = &output;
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
    if (state.window == WindowInput::valid_offset || state.window == WindowInput::roi_multiline) *out = {-4, -3};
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

namespace {
class Capture final : public mws::DesktopDupScreencap {
public:
    Capture() : DesktopDupScreencap(mws::CaptureTarget::monitor("test")) {
        source_.native_id = reinterpret_cast<uintptr_t>(monitor);
        source_.desktop_rect = {0, 0, 1, 1};
        source_.pixel_width = source_.pixel_height = 1;
    }
    uint64_t native_ns() const { return native_sampled_at_ns_; }
};

bool check_native_time() {
    state = {};
    LARGE_INTEGER frequency {};
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return false;
    Capture capture;
    state.present_ticks = frequency.QuadPart;
    const bool present = capture.capture_image() && capture.native_ns() == 1'000'000'000;
    state.present_ticks = 0;
    const bool pointer_only = capture.capture_image() && capture.native_ns() == 0;
    state.present_ticks = -1;
    const bool invalid = capture.capture_image() && capture.native_ns() == 0;
    std::printf("DXGI clock: present=%d pointer_only_unknown=%d invalid_unknown=%d\n", present, pointer_only, invalid);
    return present && pointer_only && invalid;
}

bool check(const char* name, Failure injected, uint32_t code, HRESULT native, const char* step,
           int acquired = 0, int frames = 0, int textures = 0, int maps = 0) {
    state = {};
    state.fail = injected;
    Capture capture;
    const auto image = capture.capture_image();
    const auto& error = capture.last_error();
    const bool ok = !image && error.code == code && error.stage == MAA_WS_STAGE_CAPTURE &&
        error.method == MAA_WS_METHOD_DXGI_DESKTOP_DUP && error.native_code == native &&
        std::strcmp(error.native_domain, FAILED(native) ? "HRESULT" : "") == 0 && std::strstr(error.message, step) &&
        state.acquisitions == acquired && state.released_frames == frames && state.released_resources == frames &&
        state.released_textures == textures && state.maps == maps && state.unmaps == 0;
    if (!ok) std::fprintf(stderr, "%s: frame=%d code=%u native=%08lx message=%s acquire=%d frame_release=%d texture_release=%d\n",
                          name, bool(image), error.code, static_cast<unsigned long>(error.native_code), error.message,
                          state.acquisitions, state.released_frames, state.released_textures);
    return ok;
}

class WindowCapture final : public mws::DesktopDupWindowScreencap {
public:
    explicit WindowCapture(uint64_t id) : DesktopDupWindowScreencap(mws::CaptureTarget::window(id, MAA_WS_PLATFORM_WINDOWS)) {
        source_.monitor.native_id = reinterpret_cast<uintptr_t>(monitor);
        source_.desktop_rect = state.window == WindowInput::roi_multiline ? MaaWSRect {-4, -3, 2, 2} :
            state.window == WindowInput::valid_offset ? MaaWSRect {-4, -3, 1, 1} : MaaWSRect {0, 0, 1, 1};
    }
};

bool check_window(WindowInput input, uint32_t code, const char* step, int64_t native = 0, const char* domain = "",
                  Failure dxgi = Failure::none) {
    state = {};
    state.window = input;
    state.fail = dxgi;
    const int expected_acquisitions = input == WindowInput::no_handle ? 0 : 1;
    const int expected_readbacks = dxgi == Failure::none ? expected_acquisitions : 0;
    const int expected_origins = input == WindowInput::client_query || input == WindowInput::empty_client ? 0 : expected_readbacks;
    WindowCapture capture(expected_acquisitions ? window_id : 0);
    const auto frame = capture.capture_image();
    const auto& error = capture.last_error();
    const auto* pixel = state.pixel + (input == WindowInput::valid_offset ? 4 : 0);
    const bool outcome = code == MAA_WS_OK ?
        frame && frame->rows == 1 && frame->cols == 1 && std::memcmp(frame->data, pixel, 3) == 0 && error.code == MAA_WS_OK :
        !frame && error.code == code && error.stage == MAA_WS_STAGE_CAPTURE &&
        error.method == MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW && error.native_code == native &&
        std::strcmp(error.native_domain, domain) == 0 && std::strstr(error.message, step);
    const bool ok = outcome && state.acquisitions == expected_acquisitions && state.released_frames == expected_readbacks &&
        state.released_resources == expected_readbacks && state.unmaps == expected_readbacks &&
        state.client_queries == expected_readbacks && state.origin_queries == expected_origins;
    if (!ok) std::fprintf(stderr, "window %s: frame=%d code=%u native=%lld domain=%s message=%s client=%d\n",
                          step, bool(frame), error.code, static_cast<long long>(error.native_code), error.native_domain,
                          error.message, state.client_queries);
    return ok;
}

template<class Backend>
bool check_recovery(Backend& capture, Failure loss, HRESULT native) {
    const auto initial = capture.capture_image();
    state.fail = loss;
    const auto failed = capture.capture_image();
    const auto error = capture.last_error();
    const bool released = state.released_duplications == 1 && state.released_devices == 1 && state.released_contexts == 1;
    state.fail = Failure::duplicate;
    const auto denied = capture.capture_image();
    const auto denial = capture.last_error();
    state.fail = Failure::none;
    state.pixel[0] = 33;
    const auto retry = capture.capture_image();
    capture.inactive();
    const int expected_frames = loss == Failure::map_device_lost ? 3 : 2;
    const bool balanced = state.duplications == 2 && state.released_duplications == 2 && state.devices == 3 &&
        state.released_devices == 3 && state.released_contexts == 3 && state.released_frames == expected_frames &&
        state.released_resources == expected_frames && state.unmaps == 2;
    const bool ok = initial && !failed && error.code == MAA_WS_CAPTURE_FAILED && error.native_code == native && released &&
        !denied && denial.code == MAA_WS_PERMISSION_DENIED && denial.native_code == E_ACCESSDENIED &&
        retry && retry->data[0] == 33 && initial->data[0] == 9 && balanced;
    std::printf("dxgi recovery HRESULT=%08lx frame_on_loss=%d released_before_retry=%d frame_on_denial=%d recovery=%d devices=%d/%d duplications=%d/%d frames=%d/%d\n",
        static_cast<unsigned long>(error.native_code), bool(failed), released, bool(denied), bool(retry), state.released_devices,
        state.devices, state.released_duplications, state.duplications, state.released_frames, state.released_resources);
    return ok;
}

bool check_all_recovery() {
    bool ok = true;
    for (const auto& [loss, code] : {std::pair{Failure::access_lost, DXGI_ERROR_ACCESS_LOST},
                                    std::pair{Failure::acquire, DXGI_ERROR_DEVICE_REMOVED},
                                    std::pair{Failure::map_device_lost, DXGI_ERROR_DEVICE_RESET}}) {
        state = {};
        { Capture backend; ok &= check_recovery(backend, loss, code); }
        state = {};
        { WindowCapture backend(window_id); ok &= check_recovery(backend, loss, code); }
    }
    return ok;
}

// The native window backend and C frame view must expose only the requested pixels.
bool check_compact_window_roi() {
    state = {};
    state.window = WindowInput::roi_multiline;
    constexpr unsigned char mapped[] {
        1,1,1,255, 11,12,13,255, 21,22,23,255, 91,92,93,255, 0xee,0xee,0xee,0xee,
        81,82,83,255, 31,32,33,255, 41,42,43,255, 2,2,2,255, 0xee,0xee,0xee,0xee,
    };
    std::memcpy(state.pixel, mapped, sizeof(mapped));
    auto image = WindowCapture(window_id).capture_image();
    if (!image) return false;
    mws::CaptureFrame frame {std::move(*image), {}, {}};
    MaaWSImageView view {};
    view.struct_size = sizeof(view);
    constexpr unsigned char expected_window[] {11,12,13, 21,22,23, 31,32,33, 41,42,43};
    const bool published = MaaWSFrameGetImage(&frame, &view);
    const bool ok = published && frame.image.step == 6 && view.channels == 3 && view.width == 2 && view.height == 2 &&
        view.step == 6 && view.data_size == sizeof(expected_window) && view.data &&
        std::memcmp(view.data, expected_window, sizeof(expected_window)) == 0 &&
        state.unmaps == 1 && state.released_frames == 1;
    if (!ok) std::fprintf(stderr, "DXGI window ROI: published=%d, step=%llu (expected 6), size=%llu (expected 12)\n",
        published, static_cast<unsigned long long>(view.step), static_cast<unsigned long long>(view.data_size));
    return ok;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "recovery") == 0) return check_all_recovery() ? 0 : 1;
    bool ok = check_compact_window_roi();
    ok &= check_native_time();
    ok &= check_all_recovery();
    ok &= check("texture interface", Failure::query, MAA_WS_CAPTURE_FAILED, E_NOINTERFACE, "ID3D11Texture2D", 1, 1);
    ok &= check("staging allocation", Failure::staging, MAA_WS_CAPTURE_FAILED, E_OUTOFMEMORY, "CreateTexture2D", 1, 1, 1);
    ok &= check("texture map", Failure::map, MAA_WS_CAPTURE_FAILED, E_FAIL, "map", 1, 1, 1, 1);
    ok &= check("device removed while acquiring", Failure::acquire, MAA_WS_CAPTURE_FAILED, DXGI_ERROR_DEVICE_REMOVED, "AcquireNextFrame", 1);
    ok &= check("duplication access lost", Failure::access_lost, MAA_WS_CAPTURE_FAILED, DXGI_ERROR_ACCESS_LOST, "access lost", 1);
    ok &= check("initial factory", Failure::factory, MAA_WS_CAPTURE_FAILED, E_OUTOFMEMORY, "CreateDXGIFactory1");
    ok &= check("factory during output selection", Failure::second_factory, MAA_WS_CAPTURE_FAILED, E_OUTOFMEMORY, "CreateDXGIFactory1");
    ok &= check("adapter enumeration", Failure::adapters, MAA_WS_CAPTURE_FAILED, E_FAIL, "EnumAdapters");
    ok &= check("output enumeration", Failure::outputs, MAA_WS_CAPTURE_FAILED, E_FAIL, "EnumOutputs");
    ok &= check("no matching output", Failure::empty, MAA_WS_TARGET_NOT_FOUND, S_OK, "absent");
    ok &= check("output description during enumeration", Failure::describe, MAA_WS_CAPTURE_FAILED, E_FAIL, "GetDesc");
    ok &= check("output interface", Failure::output_interface, MAA_WS_CAPTURE_FAILED, E_NOINTERFACE, "IDXGIOutput1");
    ok &= check("resolved output description", Failure::resolved_description, MAA_WS_CAPTURE_FAILED, E_FAIL, "GetDesc");
    ok &= check("create device", Failure::device, MAA_WS_CAPTURE_FAILED, DXGI_ERROR_UNSUPPORTED, "D3D11CreateDevice");
    ok &= check("duplicate permission", Failure::duplicate, MAA_WS_PERMISSION_DENIED, E_ACCESSDENIED, "DuplicateOutput");
    state = {};
    Capture capture;
    const auto image = capture.capture_image();
    if (!image || image->rows != 1 || image->cols != 1 || std::memcmp(image->data, state.pixel, 3) ||
        state.acquisitions != 1 || state.released_frames != 1 || state.released_resources != 1 || state.unmaps != 1) {
        std::fputs("successful capture control failed\n", stderr);
        ok = false;
    }
    ok &= check_window(WindowInput::client_query, MAA_WS_CAPTURE_FAILED, "GetClientRect", ERROR_INVALID_WINDOW_HANDLE, "Win32");
    ok &= check_window(WindowInput::client_origin, MAA_WS_CAPTURE_FAILED, "ClientToScreen", ERROR_ACCESS_DENIED, "Win32");
    ok &= check_window(WindowInput::origin_without_error, MAA_WS_CAPTURE_FAILED, "ClientToScreen");
    ok &= check_window(WindowInput::output_query, MAA_WS_CAPTURE_FAILED, "GetDesc", DXGI_ERROR_ACCESS_LOST, "HRESULT");
    ok &= check_window(WindowInput::empty_client, MAA_WS_UNSUPPORTED_GEOMETRY, "client area");
    ok &= check_window(WindowInput::empty_output, MAA_WS_UNSUPPORTED_GEOMETRY, "output bounds");
    ok &= check_window(WindowInput::outside_frame, MAA_WS_UNSUPPORTED_GEOMETRY, "outside");
    ok &= check_window(WindowInput::extreme_origin, MAA_WS_UNSUPPORTED_GEOMETRY, "outside");
    ok &= check_window(WindowInput::no_handle, MAA_WS_TARGET_NOT_FOUND, "window handle");
    ok &= check_window(WindowInput::valid, MAA_WS_CAPTURE_FAILED, "access lost", DXGI_ERROR_ACCESS_LOST, "HRESULT", Failure::access_lost);
    ok &= check_window(WindowInput::valid, MAA_WS_OK, "valid crop");
    ok &= check_window(WindowInput::valid_offset, MAA_WS_OK, "valid offset crop on a negative-origin monitor");
    if (ok) std::puts("DXGI preserves native error attribution across setup, readback and window cropping.");
    return ok ? 0 : 1;
}
