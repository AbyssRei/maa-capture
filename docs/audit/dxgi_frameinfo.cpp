// Original extracted DXGI frame acquisition bodies on controlled COM stand-ins.
// The Manager and TargetScreencapBase are real; only monitor enumeration and
// source validation touch the current Windows desktop, not its pixels or mouse.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Logger.h"
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

struct FakeTexture { void Release() {} };
struct FakeResource {
    FakeTexture texture;
    int released = 0;
    HRESULT QueryInterface(int, void** out) { *out = &texture; return S_OK; }
    void Release() { ++released; }
};
struct FakeDup {
    DXGI_OUTDUPL_FRAME_INFO info {};
    FakeResource resource;
    int acquisitions = 0, released = 0;
    UINT remaining_simulated_ms = 0;
    std::vector<UINT> timeouts;
    HRESULT AcquireNextFrame(UINT timeout, DXGI_OUTDUPL_FRAME_INFO* out, FakeResource** resource_out) {
        ++acquisitions; timeouts.push_back(timeout);
        if (timeout < remaining_simulated_ms) {
            remaining_simulated_ms -= timeout;
            return DXGI_ERROR_WAIT_TIMEOUT;
        }
        remaining_simulated_ms = 0;
        *out = info; *resource_out = &resource; return S_OK;
    }
    void ReleaseFrame() { ++released; }
    void Release() {}
};
struct FakeContext {
    std::vector<uint8_t> pixels;
    UINT width = 1;
    FakeContext(UINT w, UINT h) : pixels(size_t(w) * h * 4, 0), width(w) {
        for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
    }
    void CopyResource(FakeTexture*, FakeTexture*) {}
    HRESULT Map(FakeTexture*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
        out->pData = pixels.data(); out->RowPitch = width * 4; return S_OK;
    }
    void Unmap(FakeTexture*, UINT) {}
};
struct FakeDevice { HRESULT GetDeviceRemovedReason() { return S_OK; } };
namespace cv {
struct Mat {
    mws::Image image;
    Mat(int h, int w, int, void* p, size_t stride) : image(mws::Image::wrap(h, w, 4, p, stride)) {}
};
}
#define CV_8UC4 4
struct FakeOperation {
    int checks = 0;
    bool cancel_after_first_check = false;
    bool check(MaaWSError&, uint64_t) { return !(cancel_after_first_check && ++checks > 1); }
    UINT poll_ms() { return 20; }
};
struct FakeState {
    FakeDup duplication;
    FakeContext context;
    FakeTexture texture;
    FakeDevice device;
    FakeDup* dxgi_dup_ = &duplication;
    FakeContext* d3d_context_ = &context;
    FakeTexture* readable_texture_ = &texture;
    FakeDevice* d3d_device_ = &device;
    D3D11_TEXTURE2D_DESC texture_desc_ {};
    FakeOperation* operation_ = nullptr;
    MaaWSError error_ {};
    uint64_t method_ = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    void* current_monitor_ = this;
    FakeState(UINT w, UINT h) : context(w, h) { texture_desc_.Width = w; texture_desc_.Height = h; }
    bool init_texture(FakeTexture*) { return true; }
    void uninit() {}
};
namespace upstream_probe {
struct DesktopDupScreencap : FakeState {
    using FakeState::FakeState;
    std::optional<cv::Mat> screencap_impl();
};
}
namespace local_probe {
using mws::Image;
using mws::capture_error;
struct DesktopDupScreencap : FakeState {
    using FakeState::FakeState;
    std::optional<Image> screencap_impl();
};
}
#define IDXGIResource FakeResource
#define ID3D11Texture2D FakeTexture
#define __uuidof(type) 0
#include "dxgi_frameinfo_extracted.inc"
#undef __uuidof
#undef ID3D11Texture2D
#undef IDXGIResource

namespace mws {
struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& manager, std::shared_ptr<ScreencapBase> unit) {
        manager.units_.emplace("DXGI_DesktopDup", std::move(unit));
    }
};
}
class Adapter final : public mws::TargetScreencapBase {
public:
    Adapter(mws::CaptureTarget target, UINT w, UINT h)
        : TargetScreencapBase(target, MAA_WS_METHOD_DXGI_DESKTOP_DUP), backend(w, h) {}
    local_probe::DesktopDupScreencap backend;
protected:
    std::optional<mws::Image> capture_image() override {
        auto image = backend.screencap_impl();
        return image ? std::optional<mws::Image>(mws::bgra_to_bgr(*image)) : std::nullopt;
    }
};

int main() {
    {
        upstream_probe::DesktopDupScreencap upper(2, 2);
        upper.duplication.remaining_simulated_ms = 55;
        const auto u = upper.screencap_impl();
        local_probe::DesktopDupScreencap local(2, 2);
        local.duplication.remaining_simulated_ms = 55;
        const auto l = local.screencap_impl();
        bool local_bounded = true;
        for (auto timeout : local.duplication.timeouts) local_bounded &= timeout <= 20;
        std::printf("delayed simulated frame: upstream calls=%d timeout=%u local calls=%d bounded=%d both_returned=%d\n",
                    upper.duplication.acquisitions, upper.duplication.timeouts.at(0), local.duplication.acquisitions,
                    local_bounded, bool(u) && bool(l));
        if (!u || !l || upper.duplication.acquisitions != 1 || upper.duplication.timeouts.at(0) != 2000 ||
            local.duplication.acquisitions < 2 || !local_bounded) return 5;
        local_probe::DesktopDupScreencap cancelled(2, 2);
        FakeOperation operation; operation.cancel_after_first_check = true; cancelled.operation_ = &operation;
        const auto c = cancelled.screencap_impl();
        std::printf("simulated cancellation after acquisition: returned=%d frame_releases=%d resource_releases=%d\n",
                    bool(c), cancelled.duplication.released, cancelled.duplication.resource.released);
        if (c || cancelled.duplication.released != 1 || cancelled.duplication.resource.released != 1) return 6;
    }
    for (bool masked : {false, true}) {
        upstream_probe::DesktopDupScreencap upper(2, 2);
        local_probe::DesktopDupScreencap local(2, 2);
        for (auto* state : {static_cast<FakeState*>(&upper), static_cast<FakeState*>(&local)}) {
            state->duplication.info.LastPresentTime.QuadPart = 0;
            state->duplication.info.LastMouseUpdateTime.QuadPart = 123;
            state->duplication.info.ProtectedContentMaskedOut = masked;
        }
        auto u = upper.screencap_impl(); auto l = local.screencap_impl();
        if (!u || !l || upper.duplication.released != 1 || local.duplication.released != 1 ||
            u->image.data[0] != 0 || l->data[0] != 0) return 1;
        std::printf("source bodies: pointer-only masked=%d both returned image\n", masked);
    }
    MaaWSError error {};
    auto snapshot = mws::MonitorSnapshot::create(error);
    if (!snapshot) { std::puts("no monitor snapshot; Manager test skipped"); return 77; }
    const MaaWSMonitorInfo* monitor = nullptr;
    for (const auto& item : snapshot->items) if (item.identity_scope != MAA_WS_IDENTITY_AMBIGUOUS && item.pixel_width && item.pixel_height) { monitor = &item; break; }
    if (!monitor) { std::puts("no unambiguous monitor; Manager test skipped"); return 77; }
    auto target = mws::CaptureTarget::monitor(monitor->monitor_key);
    uint32_t limitations[2] {};
    for (bool masked : {false, true}) {
        mws::CaptureOptions options {target, mws::Method_DXGI_DesktopDup};
        options.policy_flags = MAA_WS_POLICY_FRESH_ONLY;
        auto adapter = std::make_shared<Adapter>(target, monitor->pixel_width, monitor->pixel_height);
        adapter->backend.duplication.info.LastPresentTime.QuadPart = 0;
        adapter->backend.duplication.info.LastMouseUpdateTime.QuadPart = 123;
        adapter->backend.duplication.info.ProtectedContentMaskedOut = masked;
        mws::ScreencapMgr manager(options);
        mws::ScreencapMgrTestAccess::add(manager, adapter);
        if (!manager.connect()) return 2;
        auto frame = manager.screencap();
        if (!frame || frame->sample.flags != MAA_WS_SAMPLE_NEW || !frame->sample.sampled_at_ns ||
            adapter->backend.duplication.acquisitions != 2 || frame->image.data[0] != 0) return 3;
        limitations[masked] = frame->source.limitations;
        std::printf("actual Manager: pointer-only masked=%d delivered NEW under fresh-only; limitations=%u, acquisitions=%d\n",
                    masked, limitations[masked], adapter->backend.duplication.acquisitions);
    }
    if (limitations[0] != limitations[1]) return 4;
}
