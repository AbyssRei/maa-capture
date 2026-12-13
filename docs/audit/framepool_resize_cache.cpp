#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/Logger.h"
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>

// Original cleanup, resize and no-frame branches; WinRT, D3D and cache are modeled.
namespace winrt {
struct hresult_error { int code() const { return -1; } std::string message() const { return {}; } };
inline std::string to_string(const std::string& s) { return s; }
namespace Windows::Graphics { struct SizeInt32 { int Width = 0, Height = 0; }; }
}
static BOOL FakeIsWindow(HWND) { return TRUE; }
#define IsWindow FakeIsWindow
struct Image { int width = 0, height = 0; bool empty() const { return !width; } Image clone() const { return *this; } };
struct FakeFlag { bool value = false; bool load() const { return value; } };
struct FakeDevice {
    HRESULT removed = S_OK; int queries = 0;
    HRESULT GetDeviceRemovedReason() { ++queries; return removed; }
};
struct FakeItem {
    bool present = true;
    explicit operator bool() const { return present; }
    FakeItem& operator=(std::nullptr_t) { present = false; return *this; }
    winrt::Windows::Graphics::SizeInt32 Size() const { return {120, 90}; }
    void Closed(int) {}
};
struct FakeObject {
    bool present = true;
    explicit operator bool() const { return present; }
    FakeObject& operator=(std::nullptr_t) { present = false; return *this; }
    void Close() {}
    void FrameArrived(int) {}
};
constexpr int MAA_WS_TARGET_CHANGED = 1, MAA_WS_STAGE_CAPTURE = 2, MAA_WS_CAPTURE_FAILED = 3, MAA_WS_TIMEOUT = 4;
int capture_error(int code, int, const char*, int, HRESULT = 0, const char* = "") { return code; }
struct Base {
    FakeItem cap_item_; FakeObject cap_session_, cap_frame_pool_, readable_texture_;
    std::shared_ptr<FakeFlag> source_closed_ = std::make_shared<FakeFlag>();
    std::shared_ptr<FakeFlag> frame_ready_ = std::make_shared<FakeFlag>();
    std::shared_ptr<FakeDevice> d3d_device_ = std::make_shared<FakeDevice>();
    std::shared_ptr<int> d3d_context_ = std::make_shared<int>(1);
    int closed_token_ = 0, arrived_token_ = 0, texture_desc_ = 0, method_ = 0, error_ = 0;
    int64_t native_sample_time_ = 100; int cache_invalidations = 0, init_calls = 0;
    bool cached_frame = true;
    Image cached_image_ {100, 80};
    HWND hwnd_ = reinterpret_cast<HWND>(1);
    std::pair<int,int> last_capture_size_ {100, 80};
    void invalidate_session() { ++cache_invalidations; cached_frame = false; }
    bool init() {
        ++init_calls; cap_item_.present = cap_session_.present = cap_frame_pool_.present = true;
        last_capture_size_ = {120,90}; d3d_device_ = std::make_shared<FakeDevice>();
        return true;
    }
};
namespace upstream_probe { struct FramePoolScreencap : Base { void uninit(); bool check_and_handle_size_changed(); std::optional<Image> no_frame(); }; }
namespace local_probe {
inline int framepool_error(const char*, int code) { return code; }
struct FramePoolScreencap : Base { void uninit(); bool check_and_handle_size_changed(); std::optional<Image> no_frame(); };
}
#include "framepool_resize_extracted.inc"
#include "framepool_cache_extracted.inc"

bool check_no_frame(const char* name, bool closed, HRESULT removed, int expected_error, bool expect_invalidation) {
    upstream_probe::FramePoolScreencap upstream;
    local_probe::FramePoolScreencap local;
    upstream.source_closed_->value = local.source_closed_->value = closed;
    upstream.d3d_device_->removed = local.d3d_device_->removed = removed;
    auto device = local.d3d_device_;
    auto upper = upstream.no_frame();
    auto lower = local.no_frame();
    std::printf("%s: upper_replay=%d local_frame=%d local_error=%d invalidations=%d local_cached=%d device_queries=%d\n",
        name, bool(upper), bool(lower), local.error_, local.cache_invalidations, local.cached_frame, device->queries);
    return upper && upper->width == 100 && upper->height == 80 && !lower && local.error_ == expected_error &&
        local.cache_invalidations == int(expect_invalidation) && local.cached_frame == !expect_invalidation &&
        device->queries == (closed ? 0 : 1);
}

int main() {
    upstream_probe::FramePoolScreencap u; local_probe::FramePoolScreencap l;
    if (!u.check_and_handle_size_changed() || !l.check_and_handle_size_changed()) return 1;
    if (u.init_calls != 1 || l.init_calls != 1 || l.cached_frame || l.cache_invalidations != 1) return 2;
    auto old = u.no_frame(); auto none = l.no_frame();
    if (!old || old->width != 100 || old->height != 80 || none || l.error_ != MAA_WS_TIMEOUT) return 3;
    std::printf("resized 100x80 -> 120x90, simulated no frame: upstream returns %dx%d cached image, local timeout and cache invalidated\n", old->width, old->height);
    return check_no_frame("ordinary timeout", false, S_OK, MAA_WS_TIMEOUT, false) &&
        check_no_frame("item closed", true, S_OK, MAA_WS_TARGET_CHANGED, true) &&
        check_no_frame("device removed", false, E_FAIL, MAA_WS_CAPTURE_FAILED, true) &&
        check_no_frame("closed and removed", true, E_FAIL, MAA_WS_TARGET_CHANGED, true) ? 0 : 4;
}
