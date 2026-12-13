// Executes only the exact extracted queue-drain/wait blocks, not full capture.
#include "MaaUtils/Logger.h"
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>
#include <thread>

struct Queue;
struct Frame {
    Queue* queue = nullptr;
    Frame(std::nullptr_t = nullptr) {}
    explicit Frame(Queue* value) : queue(value) {}
    explicit operator bool() const { return queue != nullptr; }
    void Close();
};
struct Queue {
    // Number of successful consecutive reads before the first empty result;
    // this does not model 16 frames simultaneously resident in a real pool.
    int frames_before_empty = 0, calls = 0, closed = 0;
    bool observed_empty = false;
    Frame TryGetNextFrame() {
        ++calls;
        if (frames_before_empty > 0) { --frames_before_empty; return Frame(this); }
        if (!observed_empty) { observed_empty = true; return nullptr; }
        return Frame(this); // A new frame arrives after the queue first became empty.
    }
};
void Frame::Close() { ++queue->closed; }
namespace winrt {
struct hresult_error { int code() const { return -1; } std::string message() const { return {}; } };
inline std::string to_string(const std::string& s) { return s; }
namespace Windows::Graphics::Capture { using Direct3D11CaptureFrame = Frame; }
}
inline auto duration_since(std::chrono::steady_clock::time_point start) { return std::chrono::steady_clock::now() - start; }
enum { MAA_WS_CAPTURE_FAILED = 1, MAA_WS_STAGE_CAPTURE = 2 };
inline int capture_error(int, int, const char*, int) { return 1; }
inline int framepool_error(const char*, int) { return 2; }
struct Operation { bool check(int&, int) { return true; } };
struct Base {
    Queue cap_frame_pool_;
    bool refreshing_cache_ = false;
    int error_ = 0, method_ = 0, uninit_calls = 0;
    Operation* operation_ = nullptr;
    void uninit() { ++uninit_calls; }
};
namespace upstream_probe { struct FramePoolProbe : Base { std::optional<int> run(); }; }
namespace local_probe { struct FramePoolProbe : Base { std::optional<int> run(); }; }
#include "framepool_drain_extracted.inc"

int main() {
    for (int count : {0, 15, 16, 17}) {
        upstream_probe::FramePoolProbe upper; upper.cap_frame_pool_.frames_before_empty = count;
        local_probe::FramePoolProbe local; local.cap_frame_pool_.frames_before_empty = count;
        const bool upper_result = upper.run().has_value();
        const bool local_result = local.run().has_value();
        std::printf("consecutive=%d upper_success=%d upper_closed=%d upper_calls=%d local_success=%d local_closed=%d local_calls=%d local_uninit=%d\n",
            count, upper_result, upper.cap_frame_pool_.closed, upper.cap_frame_pool_.calls,
            local_result, local.cap_frame_pool_.closed, local.cap_frame_pool_.calls, local.uninit_calls);
        if (!upper_result || upper.cap_frame_pool_.closed != count || upper.cap_frame_pool_.calls != count + 2) return 1;
        if (count < 16) {
            if (!local_result || local.cap_frame_pool_.closed != count || local.uninit_calls != 0 || local.cap_frame_pool_.calls != count + 2) return 2;
        } else {
            if (local_result || local.cap_frame_pool_.closed != 16 || local.uninit_calls != 1 || local.cap_frame_pool_.calls != 16) return 3;
        }
    }
    return 0;
}
