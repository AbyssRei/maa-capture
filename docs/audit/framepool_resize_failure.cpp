#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/Logger.h"
#include <cstdio>
#include <utility>
#include <string>

// Isolated state-machine probe. The original size-change methods call these
// fakes instead of WinRT, D3D or a real window; no resources are actually held.
namespace winrt {
struct hresult_error { int code() const { return -1; } std::string message() const { return {}; } };
inline std::string to_string(const std::string& s) { return s; }
namespace Windows::Graphics { struct SizeInt32 { int Width = 0, Height = 0; }; }
}
static BOOL FakeIsWindow(HWND) { return TRUE; }
#define IsWindow FakeIsWindow
struct FakeItem {
    bool present = true;
    explicit operator bool() const { return present; }
    winrt::Windows::Graphics::SizeInt32 Size() const { return {120, 90}; }
};
struct FakeFramePoolBase {
    FakeItem cap_item_;
    HWND hwnd_ = reinterpret_cast<HWND>(1);
    std::pair<int, int> last_capture_size_ {100, 80};
    bool partial_frame_pool = true;
    int uninit_calls = 0, init_calls = 0, error_ = 0;
    void uninit() { ++uninit_calls; cap_item_.present = false; partial_frame_pool = false; last_capture_size_ = {}; }
    bool init() { ++init_calls; cap_item_.present = true; partial_frame_pool = true; return false; }
};
namespace upstream_probe { struct FramePoolScreencap : FakeFramePoolBase { bool check_and_handle_size_changed(); }; }
namespace local_probe {
inline int framepool_error(const char*, int code) { return code; }
struct FramePoolScreencap : FakeFramePoolBase { bool check_and_handle_size_changed(); };
}
#include "framepool_resize_extracted.inc"

template<class T> bool run() {
    T capture;
    if (capture.check_and_handle_size_changed()) return false;
    if (capture.uninit_calls != 1 || capture.init_calls != 1 || !capture.partial_frame_pool || !capture.cap_item_) return false;
    if (capture.check_and_handle_size_changed()) return false;
    return capture.uninit_calls == 2 && capture.init_calls == 2 && capture.partial_frame_pool;
}
int main() {
    if (!run<upstream_probe::FramePoolScreencap>() || !run<local_probe::FramePoolScreencap>()) return 1;
    std::puts("Both resize methods: failed reinit leaves fake partially initialized resources; next size check clears and retries");
}
