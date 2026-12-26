#include "windows_dxgi_fixture.hpp"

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
