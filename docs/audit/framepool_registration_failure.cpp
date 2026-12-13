#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/Logger.h"
#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

// Extracted local capture_image(), its initialization entry, resize method,
// and event registration. All WinRT, worker, device and window APIs are fakes.
namespace winrt {
struct hresult_error { int code() const { return -1; } std::string message() const { return {}; } };
inline std::string to_string(const std::string& s) { return s; }
namespace Windows::Graphics { struct SizeInt32 { int Width = 0, Height = 0; }; }
}
static BOOL FakeIsWindow(HWND) { return TRUE; }
#define IsWindow FakeIsWindow
struct Image {};
struct FakeItem {
    bool present = false;
    winrt::Windows::Graphics::SizeInt32 size {100, 80};
    explicit operator bool() const { return present; }
    winrt::Windows::Graphics::SizeInt32 Size() const { return size; }
};
struct FakePool {
    bool present = false, fail_registration = true;
    explicit operator bool() const { return present; }
    template<class T> int FrameArrived(T) {
        if (fail_registration) { fail_registration = false; throw winrt::hresult_error{}; }
        return 12;
    }
};
constexpr int MAA_WS_OK = 0, MAA_WS_TIMEOUT = 1;
struct FakeError { int code = 0; };
FakeError capture_error(int code, int, const char*) { return {code}; }
FakeError framepool_error(const char*, int code) { return {code}; }
struct RefreshScope { explicit RefreshScope(bool&) {} };
struct FramePoolScreencap {
    struct Worker {
        explicit Worker(FramePoolScreencap*) {}
        std::optional<Image> invoke(std::function<std::optional<Image>()> f) { return f(); }
    };
    std::unique_ptr<Worker> worker_;
    FakeItem cap_item_;
    FakePool cap_frame_pool_;
    std::shared_ptr<std::atomic_bool> frame_ready_;
    HWND hwnd_ = reinterpret_cast<HWND>(1);
    std::pair<int, int> last_capture_size_ {};
    int arrived_token_ = 0, invalidations = 0, initializations = 0, cleanups = 0;
    FakeError error_;
    bool cache_timeout_ = false, cached_frame_ = false, refreshing_cache_ = false;
    void invalidate_session() { ++invalidations; }
    void uninit() { ++cleanups; cap_frame_pool_.present = cap_item_.present = false; frame_ready_.reset(); last_capture_size_ = {}; }
    bool init() {
        ++initializations; cap_item_.present = cap_frame_pool_.present = true;
        register_arrival();
        last_capture_size_ = {cap_item_.size.Width, cap_item_.size.Height}; return true;
    }
    void register_arrival();
    bool check_and_handle_size_changed();
    std::optional<Image> capture_on_worker();
    std::optional<Image> capture_image();
};
#include "framepool_registration_extracted.inc"

int main() {
    FramePoolScreencap failed;
    if (failed.capture_image() || failed.error_.code != -1 || failed.initializations != 1 || failed.cleanups != 0 ||
        !failed.cap_frame_pool_ || !failed.frame_ready_ || failed.invalidations != 1) return 1;
    if (!failed.capture_image() || failed.initializations != 2 || failed.cleanups != 1 || !failed.cap_frame_pool_) return 2;
    FramePoolScreencap ok;
    ok.cap_frame_pool_.fail_registration = false;
    if (!ok.capture_image() || ok.initializations != 1 || ok.cleanups != 0 || ok.error_.code != MAA_WS_OK) return 3;
    ok.cap_item_.size = {120, 90}; ok.cap_frame_pool_.fail_registration = true;
    if (ok.capture_image() || ok.error_.code != -1 || ok.initializations != 2 || ok.cleanups != 1 ||
        !ok.cap_frame_pool_ || !ok.frame_ready_ || ok.invalidations != 1) return 4;
    if (!ok.capture_image() || ok.initializations != 3 || ok.cleanups != 2 ||
        ok.last_capture_size_ != std::pair<int, int>{120, 90}) return 5;
    std::puts("Injected event registration exception: first call retains fake partial pool; next call cleans and reinitializes.");
    std::puts("The same occurs after a simulated size change, then a second size check cleans and reinitializes.");
}
