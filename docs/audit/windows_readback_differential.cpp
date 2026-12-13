// Real backend source segments, but only synthetic textures, geometry and API outcomes.
#include "MaaUtils/SafeWindows.hpp"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>
#include "MaaUtils/NoWarningCV.hpp"
#include "maa-capture/CaptureTypes.hpp"
#include "maa-capture/Logger.h"
#include <array>
#include <cstring>
#include <optional>
#include <vector>

using mws::Image;
using mws::Rect;
using mws::capture_error;
using Pixel = std::array<unsigned, 4>;
constexpr Pixel original {9, 27, 81, 255};
constexpr Pixel overwritten {222, 222, 222, 222};

struct Input {
    HRESULT acquire = S_OK, query = S_OK, map = S_OK;
    bool surface = true, access = true, allocate = true, replace_on_unmap = false;
    bool client_rect = true, client_origin = true, dwm_bounds = true, fallback_bounds = true;
    bool stop_after_acquire = false;
    UINT texture_width = 3;
    LONG x = 0;
    int64_t stamp = 101;
    SIZE content {3, 2};
};
struct Counts {
    int acquire = 0, release_frame = 0, release_resource = 0, release_texture = 0;
    int copies = 0, maps = 0, unmaps = 0, teardown = 0, staging = 0;
    int client = 0, origin = 0, dwm = 0, fallback = 0;
    bool operator==(const Counts&) const = default;
};
struct Fixture;
struct FakeTexture {
    Fixture* f;
    void Release();
    void GetDesc(D3D11_TEXTURE2D_DESC* out);
};
struct FakeResource {
    Fixture* f;
    HRESULT QueryInterface(int, void** out);
    void Release();
};
struct FakeDup {
    Fixture* f;
    HRESULT AcquireNextFrame(UINT, DXGI_OUTDUPL_FRAME_INFO*, FakeResource** out);
    void ReleaseFrame();
    void Release() {}
};
struct FakeContext {
    Fixture* f;
    void CopyResource(FakeTexture*, FakeTexture*);
    HRESULT Map(FakeTexture*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out);
    void Unmap(FakeTexture*, UINT);
};
struct FakeDevice {
    Fixture* f;
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC*, const void*, FakeTexture** out);
    HRESULT GetDeviceRemovedReason() const { return S_OK; }
};
struct FakeOperation {
    Fixture* f;
    bool check(MaaWSError& error, uint64_t method);
    UINT poll_ms() const { return 20; }
};
struct Fixture {
    const Input& in;
    Counts calls;
    // Three BGRA pixels per row plus four bytes of sentinels; each valid pixel has a unique blue value.
    std::array<uint8_t, 32> bytes {9,27,81,255, 10,27,81,255, 11,27,81,255, 99,99,99,99,
                                   12,27,81,255, 13,27,81,255, 14,27,81,255, 99,99,99,99};
    std::vector<char> resources;
    FakeTexture raw {this}, staging {this};
    FakeResource resource {this};
    FakeDup dup {this};
    FakeContext context {this};
    FakeDevice device {this};
    FakeOperation operation {this};
    explicit Fixture(const Input& input) : in(input) {}
};
void FakeTexture::Release() { ++f->calls.release_texture; f->resources.push_back('T'); }
void FakeTexture::GetDesc(D3D11_TEXTURE2D_DESC* out) { out->Width = f->in.texture_width; out->Height = 2; }
HRESULT FakeResource::QueryInterface(int, void** out) {
    if (SUCCEEDED(f->in.query)) *out = &f->raw;
    return f->in.query;
}
void FakeResource::Release() { ++f->calls.release_resource; f->resources.push_back('R'); }
HRESULT FakeDup::AcquireNextFrame(UINT, DXGI_OUTDUPL_FRAME_INFO*, FakeResource** out) {
    ++f->calls.acquire;
    if (SUCCEEDED(f->in.acquire)) *out = &f->resource;
    return f->in.acquire;
}
void FakeDup::ReleaseFrame() { ++f->calls.release_frame; f->resources.push_back('F'); }
void FakeContext::CopyResource(FakeTexture*, FakeTexture*) { ++f->calls.copies; }
HRESULT FakeContext::Map(FakeTexture*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
    ++f->calls.maps;
    if (SUCCEEDED(f->in.map)) { out->pData = f->bytes.data(); out->RowPitch = 16; }
    return f->in.map;
}
void FakeContext::Unmap(FakeTexture*, UINT) {
    ++f->calls.unmaps;
    f->resources.push_back('U');
    if (f->in.replace_on_unmap) f->bytes.fill(222);
}
HRESULT FakeDevice::CreateTexture2D(const D3D11_TEXTURE2D_DESC* desc, const void*, FakeTexture** out) {
    ++f->calls.staging;
    if (desc->Usage != D3D11_USAGE_STAGING || !(desc->CPUAccessFlags & D3D11_CPU_ACCESS_READ)) return E_INVALIDARG;
    if (!f->in.allocate) return E_OUTOFMEMORY;
    *out = &f->staging;
    return S_OK;
}
bool FakeOperation::check(MaaWSError& e, uint64_t method) {
    if (f->in.stop_after_acquire && f->calls.acquire) {
        e = capture_error(MAA_WS_CANCELLED, MAA_WS_STAGE_CAPTURE, "Injected cancellation", method);
        return false;
    }
    return true;
}

struct DxgiState {
    Fixture& f;
    FakeDup* dxgi_dup_ = &f.dup;
    FakeContext* d3d_context_ = &f.context;
    FakeDevice* d3d_device_ = &f.device;
    FakeTexture* readable_texture_ = nullptr;
    void* current_monitor_ = this;
    FakeOperation* operation_ = &f.operation;
    uint64_t method_ = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    MaaWSError error_ {};
    D3D11_TEXTURE2D_DESC texture_desc_ {};
    explicit DxgiState(Fixture& fixture) : f(fixture) {}
    void uninit() { ++f.calls.teardown; dxgi_dup_ = nullptr; readable_texture_ = nullptr; current_monitor_ = nullptr; }
};
namespace upstream_probe {
struct DesktopDupScreencap : DxgiState {
    using DxgiState::DxgiState;
    bool init_texture(FakeTexture*);
    std::optional<cv::Mat> screencap_impl();
};
}
namespace local_probe {
struct DesktopDupScreencap : DxgiState {
    using DxgiState::DxgiState;
    bool init_texture(FakeTexture*);
    std::optional<Image> screencap_impl();
};
}

namespace Windows::Graphics::DirectX::Direct3D11 { struct IDirect3DDxgiInterfaceAccess {}; }
namespace winrt {
template<class> int guid_of() { return 0; }
template<class T> struct com_ptr {
    T* value = nullptr;
    com_ptr(std::nullptr_t = nullptr) {}
    T* get() const { return value; }
    T* operator->() const { return value; }
    explicit operator bool() const { return value != nullptr; }
    void** put_void() { return reinterpret_cast<void**>(&value); }
    ~com_ptr() { if (value) value->Release(); }
};
}
struct FakeAccess {
    Fixture* f;
    explicit operator bool() const { return f->in.access; }
    HRESULT GetInterface(int, void** p) const { return f->resource.QueryInterface(0, p); }
    const FakeAccess* operator->() const { return this; }
};
struct FakeSurface {
    Fixture* f;
    explicit operator bool() const { return f->in.surface; }
    template<class T> FakeAccess try_as() const { return {f}; }
};
struct FakeFrame {
    Fixture* f;
    FakeSurface Surface() const { return {f}; }
    auto SystemRelativeTime() const { return std::chrono::nanoseconds(f->in.stamp); }
    struct Size { LONG Width, Height; };
    Size ContentSize() const { return {f->in.content.cx, f->in.content.cy}; }
};
static BOOL client(HWND h, RECT* r) {
    auto& f = *reinterpret_cast<Fixture*>(h);
    ++f.calls.client;
    *r = {0, 0, 2, 2};
    return f.in.client_rect;
}
static BOOL screen(HWND h, POINT* p) {
    auto& f = *reinterpret_cast<Fixture*>(h);
    ++f.calls.origin;
    *p = {f.in.x, 0};
    return f.in.client_origin;
}
static HRESULT bounds(HWND h, DWORD, void* out, DWORD) {
    auto& f = *reinterpret_cast<Fixture*>(h);
    ++f.calls.dwm;
    *static_cast<RECT*>(out) = {0, 0, 3, 2};
    return f.in.dwm_bounds ? S_OK : E_FAIL;
}
static BOOL fallback(HWND h, RECT* rect) {
    auto& f = *reinterpret_cast<Fixture*>(h);
    ++f.calls.fallback;
    *rect = {0, 0, 3, 2};
    return f.in.fallback_bounds;
}
struct FramePoolState {
    Fixture& f;
    struct Texture { FakeTexture* value = nullptr; FakeTexture* get() const { return value; } explicit operator bool() const { return value; } };
    struct Context { FakeContext* value; FakeContext* operator->() const { return value; } };
    Texture readable_texture_;
    Context d3d_context_ {&f.context};
    HWND hwnd_ = reinterpret_cast<HWND>(&f);
    D3D11_TEXTURE2D_DESC texture_desc_ {};
    std::pair<int, int> last_capture_size_ {3, 2};
    uint64_t method_ = MAA_WS_METHOD_FRAMEPOOL;
    int64_t native_sample_time_ = 100;
    MaaWSError error_ {};
    RECT captured_bounds_ {};
    cv::Mat cached_image_;
    explicit FramePoolState(Fixture& fixture) : f(fixture) {}
    bool init_texture(const winrt::com_ptr<FakeTexture>& raw) {
        ++f.calls.staging;
        if (!f.in.allocate) return false;
        raw->GetDesc(&texture_desc_);
        readable_texture_.value = &f.staging;
        return true;
    }
    void uninit() { ++f.calls.teardown; }
};
namespace upstream_probe {
static cv::Mat bgra_to_bgr(const cv::Mat& raw) { cv::Mat result; cv::cvtColor(raw, result, cv::COLOR_BGRA2BGR); return result; }
struct FramePoolScreencap : FramePoolState { using FramePoolState::FramePoolState; std::optional<cv::Mat> readback(const FakeFrame&); };
}
namespace local_probe {
static MaaWSError framepool_error(const char* text, HRESULT code) {
    return capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, text, MAA_WS_METHOD_FRAMEPOOL, code, "HRESULT");
}
struct FramePoolScreencap : FramePoolState { using FramePoolState::FramePoolState; std::optional<Image> readback(const FakeFrame&); };
}
#define IDXGIResource FakeResource
#define ID3D11Texture2D FakeTexture
#define __uuidof(type) 0
#include "dxgi_frameinfo_extracted.inc"
#define GetClientRect client
#define ClientToScreen screen
#define DwmGetWindowAttribute bounds
#define GetWindowRect fallback
#include "windows_readback_extracted.inc"
#undef GetWindowRect
#undef DwmGetWindowAttribute
#undef ClientToScreen
#undef GetClientRect
#undef __uuidof
#undef ID3D11Texture2D
#undef IDXGIResource

struct Observation {
    bool frame = false;
    Pixel first {}, second_row {};
    int width = 0, height = 0;
    uint32_t error = 0;
    HRESULT native = S_OK;
    Counts calls;
    std::string resources;
    bool operator==(const Observation&) const = default;
};
static std::optional<Image> normalize(std::optional<cv::Mat> frame) {
    return frame ? std::optional<Image>{std::move(frame->image)} : std::nullopt;
}
static std::optional<Image> normalize(std::optional<Image> frame) { return frame; }
static Observation observe(const Fixture& f, const MaaWSError& e, const std::optional<Image>& frame) {
    Observation out {bool(frame), {}, {}, 0, 0, e.code, HRESULT(e.native_code), f.calls, {f.resources.begin(), f.resources.end()}};
    if (frame) {
        out.width = frame->cols; out.height = frame->rows;
        if (frame->empty() || frame->rows < 2 || frame->channels() < 3 || frame->channels() > 4) return out;
        for (int c = 0; c < frame->channels(); ++c) {
            out.first[c] = frame->data[c];
            out.second_row[c] = frame->data[frame->step + c];
        }
    }
    return out;
}
template<class Backend> static Observation dxgi(const Input& input) {
    Fixture fixture(input);
    Backend backend(fixture);
    auto frame = normalize(backend.screencap_impl());
    return observe(fixture, backend.error_, frame);
}
template<class Backend> static Observation framepool(const Input& input) {
    Fixture fixture(input);
    Backend backend(fixture);
    auto frame = normalize(backend.readback({&fixture}));
    return observe(fixture, backend.error_, frame);
}
static void print(const char* side, const Observation& o) {
    const auto& c = o.calls;
    std::printf(" %s ok=%d size=%dx%d first=%u,%u,%u,%u row2=%u err=%u native=%08lx "
                "acquire=%d copy=%d map=%d unmap=%d release=%d/%d/%d teardown=%d staging=%d geometry=%d/%d/%d/%d trace=%s\n",
        side, o.frame, o.width, o.height, o.first[0], o.first[1], o.first[2], o.first[3], o.second_row[0],
        o.error, static_cast<unsigned long>(o.native), c.acquire, c.copies, c.maps, c.unmaps, c.release_frame, c.release_resource,
        c.release_texture, c.teardown, c.staging, c.client, c.origin, c.dwm, c.fallback, o.resources.c_str());
}
static bool compare(const char* name, const Observation& upper, const Observation& local,
                    const Observation& expected_upper, const Observation& expected_local) {
    const bool ok = upper == expected_upper && local == expected_local && (upper == local) == (expected_upper == expected_local);
    std::printf("%s: %s (%s)\n", name, upper == local ? "same" : "different", ok ? "as recorded" : "unexpected");
    print("upstream", upper); print("local", local);
    return ok;
}
static bool dx_case(const char* name, const Input& input, const Observation& upper, const Observation& local) {
    return compare(name, dxgi<upstream_probe::DesktopDupScreencap>(input), dxgi<local_probe::DesktopDupScreencap>(input), upper, local);
}
static bool fp_case(const char* name, const Input& input, const Observation& upper, const Observation& local) {
    return compare(name, framepool<upstream_probe::FramePoolScreencap>(input), framepool<local_probe::FramePoolScreencap>(input), upper, local);
}
static Observation failed(Counts calls, std::string trace = {}, uint32_t error = 0, HRESULT native = S_OK) {
    return {false, {}, {}, 0, 0, error, native, calls, std::move(trace)};
}
static Observation frame(int width, Pixel first, Pixel second_row, Counts calls, std::string trace) {
    return {true, first, second_row, width, 2, 0, S_OK, calls, std::move(trace)};
}

int main() {
    bool ok = true;
    constexpr Pixel second {12, 27, 81, 255}, bgr {9, 27, 81, 0}, bgr_second {12, 27, 81, 0};
    const auto mapped = frame(3, original, second, {1,1,1,1,1,1,1,0,1}, "UTFR");
    ok &= dx_case("dxgi/padded-bgra", {}, mapped, mapped);
    ok &= dx_case("dxgi/storage-overwritten-at-unmap", {.replace_on_unmap = true},
        frame(3, overwritten, overwritten, mapped.calls, "UTFR"), mapped);
    ok &= dx_case("dxgi/acquire-generic-error", {.acquire = E_FAIL}, failed({1}), failed({1}, {}, MAA_WS_CAPTURE_FAILED, E_FAIL));
    ok &= dx_case("dxgi/access-lost", {.acquire = DXGI_ERROR_ACCESS_LOST}, failed({1}),
        failed({1,0,0,0,0,0,0,1}, {}, MAA_WS_CAPTURE_FAILED, DXGI_ERROR_ACCESS_LOST));
    ok &= dx_case("dxgi/query-interface-fails", {.query = E_NOINTERFACE}, failed({1,1,1}, "FR"), failed({1,1,1}, "FR"));
    ok &= dx_case("dxgi/staging-fails", {.allocate = false}, failed({1,1,1,1,0,0,0,0,1}, "TFR"), failed({1,1,1,1,0,0,0,0,1}, "TFR"));
    ok &= dx_case("dxgi/map-fails", {.map = E_ACCESSDENIED}, failed({1,1,1,1,1,1,0,0,1}, "TFR"),
        failed({1,1,1,1,1,1,0,0,1}, "TFR", MAA_WS_CAPTURE_FAILED, E_ACCESSDENIED));
    ok &= dx_case("dxgi/cancel-after-acquire", {.stop_after_acquire = true}, mapped, failed({1,1,1}, "FR", MAA_WS_CANCELLED));

    const auto full = frame(2, bgr, bgr_second, {0,0,0,1,1,1,1,0,1,1,1,1}, "UT");
    ok &= fp_case("framepool/padded-bgra", {.replace_on_unmap = true}, full, full);
    ok &= fp_case("framepool/repeated-timestamp", {.stamp = 100}, full, failed({}, {}, MAA_WS_TIMEOUT));
    ok &= fp_case("framepool/texture-size-mismatch", {.texture_width = 2}, full, failed({0,0,0,1,0,0,0,1}, "T", MAA_WS_UNSUPPORTED_GEOMETRY));
    ok &= fp_case("framepool/empty-surface", {.surface = false}, failed({}), failed({}));
    ok &= fp_case("framepool/no-dxgi-access", {.access = false}, failed({}), failed({}));
    ok &= fp_case("framepool/texture-interface-fails", {.query = E_NOINTERFACE}, failed({}), failed({}, {}, MAA_WS_CAPTURE_FAILED, E_NOINTERFACE));
    ok &= fp_case("framepool/staging-fails", {.allocate = false}, failed({0,0,0,1,0,0,0,0,1}, "T"), failed({0,0,0,1,0,0,0,0,1}, "T"));
    ok &= fp_case("framepool/map-fails", {.map = E_ACCESSDENIED}, failed({0,0,0,1,1,1,0,0,1}, "T"),
        failed({0,0,0,1,1,1,0,0,1}, "T", MAA_WS_CAPTURE_FAILED, E_ACCESSDENIED));
    ok &= fp_case("framepool/client-rect-fails-after-map", {.client_rect = false},
        failed({0,0,0,1,1,1,1,0,1,1}, "UT"), failed({0,0,0,1,1,1,1,0,1,1}, "UT"));
    ok &= fp_case("framepool/origin-fails-after-map", {.client_origin = false},
        failed({0,0,0,1,1,1,1,0,1,1,1}, "UT"), failed({0,0,0,1,1,1,1,0,1,1,1}, "UT"));
    auto with_fallback = full; with_fallback.calls.fallback = 1;
    ok &= fp_case("framepool/dwm-fallback", {.dwm_bounds = false}, with_fallback, with_fallback);
    ok &= fp_case("framepool/both-bounds-queries-fail", {.dwm_bounds = false, .fallback_bounds = false},
        failed(with_fallback.calls, "UT"), failed(with_fallback.calls, "UT"));
    ok &= fp_case("framepool/negative-crop", {.x = -1}, full, failed(full.calls, "UT", MAA_WS_UNSUPPORTED_GEOMETRY));
    ok &= fp_case("framepool/right-crop", {.x = 2}, frame(2, {10,27,81,0}, {13,27,81,0}, full.calls, "UT"),
        failed(full.calls, "UT", MAA_WS_UNSUPPORTED_GEOMETRY));
    return ok ? 0 : 1;
}
