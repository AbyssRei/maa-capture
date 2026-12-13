// Exact failure branches and local cleanup; HRESULT and COM resources are simulated.
#include <cstdint>
#include <iostream>
#include <optional>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogWarn Log()
#define LogError Log()
#define LogFunc ((void)0)
#define VAR(x) (x)
using HRESULT = int32_t;
constexpr HRESULT DXGI_ERROR_ACCESS_LOST = -1, DXGI_ERROR_WAIT_TIMEOUT = -2, OTHER_ERROR = -3;
constexpr int MAA_WS_CAPTURE_FAILED = 1, MAA_WS_TIMEOUT = 2, MAA_WS_STAGE_CAPTURE = 3;
bool FAILED(HRESULT value) { return value < 0; }
int capture_error(int code, int, const char*, int, HRESULT, const char*) { return code; }
struct Resource {
    int releases = 0;
    HRESULT removed = 0;
    void Release() { ++releases; }
    HRESULT GetDeviceRemovedReason() { return removed; }
};
struct Desc { int value = 0; };
#define DECLARE(NS) namespace NS { \
struct DesktopDupScreencap { \
    Resource texture, dup, output, adapter, factory, context, device; \
    Resource *readable_texture_ = &texture, *dxgi_dup_ = &dup, *dxgi_output_ = &output, \
        *dxgi_adapter_ = &adapter, *dxgi_factory_ = &factory, *d3d_context_ = &context, *d3d_device_ = &device; \
    Desc texture_desc_ {42}; void* current_monitor_ = this; int output_layout_ = 42; \
    bool output_just_initialized_ = true, invalidated = false; int error_ = 0, method_ = 0; \
    void invalidate_session() { invalidated = true; } \
    void uninit(); std::optional<int> failure(HRESULT); \
}; }
DECLARE(upstream)
DECLARE(local)
#include "dxgi_failure_extracted.inc"

template<class T> bool untouched(const T& x) {
    return x.readable_texture_ && x.dxgi_dup_ && x.dxgi_output_ && x.dxgi_adapter_ && x.dxgi_factory_
        && x.d3d_context_ && x.d3d_device_ && x.current_monitor_ && !x.invalidated;
}
int main() {
    {
        upstream::DesktopDupScreencap u; local::DesktopDupScreencap l;
        if (u.failure(DXGI_ERROR_ACCESS_LOST) || l.failure(DXGI_ERROR_ACCESS_LOST)) return 1;
        bool ok = !u.dxgi_dup_ && !u.readable_texture_ && !u.current_monitor_ && u.dxgi_output_
            && u.dxgi_adapter_ && u.dxgi_factory_ && u.d3d_context_ && u.d3d_device_
            && u.dup.releases == 1 && u.texture.releases == 1
            && !l.dxgi_dup_ && !l.readable_texture_ && !l.dxgi_output_ && !l.dxgi_adapter_
            && !l.dxgi_factory_ && !l.d3d_context_ && !l.d3d_device_ && !l.current_monitor_
            && l.invalidated && l.error_ == MAA_WS_CAPTURE_FAILED
            && l.dup.releases == 1 && l.texture.releases == 1 && l.output.releases == 1
            && l.adapter.releases == 1 && l.factory.releases == 1 && l.context.releases == 1 && l.device.releases == 1;
        if (!ok) return 2;
        std::cout << "access lost: upstream keeps output, adapter, factory, device and context; local releases all\n";
    }
    for (HRESULT err : {OTHER_ERROR, DXGI_ERROR_WAIT_TIMEOUT}) {
        upstream::DesktopDupScreencap u; local::DesktopDupScreencap l;
        if (u.failure(err) || l.failure(err) || !untouched(u) || !untouched(l)) return 3;
        if (l.error_ != (err == DXGI_ERROR_WAIT_TIMEOUT ? MAA_WS_TIMEOUT : MAA_WS_CAPTURE_FAILED)) return 4;
    }
    {
        upstream::DesktopDupScreencap u; local::DesktopDupScreencap l;
        u.device.removed = l.device.removed = OTHER_ERROR;
        if (u.failure(DXGI_ERROR_WAIT_TIMEOUT) || l.failure(DXGI_ERROR_WAIT_TIMEOUT) || !untouched(u)
            || l.d3d_device_ || !l.invalidated || l.error_ != MAA_WS_CAPTURE_FAILED) return 5;
        std::cout << "timeout and removed device: upstream keeps resources; local invalidates and releases\n";
    }
    std::cout << "ordinary failure and timeout with healthy device: both keep resources\n";
    return 0;
}
