// Fixed constructors and getters with the registry simulation from the existing probe.
#define main wayland_other_probe_main
#include "wayland_missing_shm.cpp"
#undef main
#include <optional>

namespace cv { struct Mat {}; }
struct Image {};
struct zwlr_screencopy_frame_v1 {};
static uint32_t requested_output = 0;
static int capture_requests = 0;
static zwlr_screencopy_frame_v1* zwlr_screencopy_manager_v1_capture_output(
    zwlr_screencopy_manager_v1*, int, wl_output* output) {
    ++capture_requests; requested_output = output ? output->id : 0;
    return new zwlr_screencopy_frame_v1;
}
struct CaptureTarget { std::size_t output_index = 0; };
enum { MAA_WS_METHOD_WLR = 1 };
struct TargetScreencapBase { TargetScreencapBase(CaptureTarget, int) {} };
namespace upstream {
struct OriginalCapture {
    explicit OriginalCapture(std::shared_ptr<WaylandClient> client);
    bool screencap(cv::Mat& image);
    std::shared_ptr<WaylandClient> client_;
    std::shared_ptr<zwlr_screencopy_manager_v1> screencopy_manager_;
    std::shared_ptr<wl_shm> shm_; std::shared_ptr<wl_output> output_;
};
}
namespace local {
struct OriginalCapture : TargetScreencapBase {
    OriginalCapture(std::shared_ptr<WaylandClient> client, CaptureTarget target);
    std::optional<Image> capture_image();
    std::shared_ptr<WaylandClient> client_;
    std::shared_ptr<zwlr_screencopy_manager_v1> screencopy_manager_;
    std::shared_ptr<wl_shm> shm_; std::shared_ptr<wl_output> output_;
};
}
#include "wlr_constructor_extracted.inc"

int main() {
    offer_output = offer_shm = true; fail_output_id = 0;
    auto upper = std::make_shared<upstream::WaylandClient>();
    if (!upper->bind_protocol()) return 1;
    upstream::OriginalCapture upper_old(upper);
    listener->global_remove(listener_data, upper->registry_.get(), 1);
    listener->global(listener_data, upper->registry_.get(), 20, "wl_output", 1);
    upstream::OriginalCapture upper_new(upper);
    auto lower = std::make_shared<local::WaylandClient>();
    if (!lower->bind_protocol()) return 2;
    local::OriginalCapture lower_old(lower, CaptureTarget{0});
    listener->global_remove(listener_data, lower->registry_.get(), 1);
    listener->global(listener_data, lower->registry_.get(), 20, "wl_output", 1);
    local::OriginalCapture lower_new0(lower, CaptureTarget{0});
    local::OriginalCapture lower_new1(lower, CaptureTarget{1});
    local::OriginalCapture lower_missing(lower, CaptureTarget{2});
    cv::Mat image;
    upper_old.screencap(image); const auto upper_old_request = requested_output;
    upper_new.screencap(image); const auto upper_new_request = requested_output;
    lower_old.capture_image(); const auto lower_old_request = requested_output;
    lower_new0.capture_image(); const auto lower_new0_request = requested_output;
    lower_new1.capture_image(); const auto lower_new1_request = requested_output;
    const int requests_before_missing = capture_requests;
    lower_missing.capture_image();
    std::printf("after remove/add: upper_existing=%u upper_new=%u local_existing=%u local_new_index0=%u local_new_index1=%u\n",
        upper_old.output_->id, upper_new.output_->id, lower_old.output_->id, lower_new0.output_->id, lower_new1.output_->id);
    std::printf("capture request output: upper_existing=%u upper_new=%u local_existing=%u local_new_index0=%u local_new_index1=%u missing_index_request=%d\n",
        upper_old_request, upper_new_request, lower_old_request, lower_new0_request, lower_new1_request,
        capture_requests != requests_before_missing);
    return upper_old.output_->id == 1 && upper_new.output_->id == 20 && lower_old.output_->id == 1 &&
           lower_new0.output_->id == 1 && lower_new1.output_->id == 20 &&
           upper_old_request == 1 && upper_new_request == 20 && lower_old_request == 1 &&
           lower_new0_request == 1 && lower_new1_request == 20 && capture_requests == requests_before_missing ? 0 : 3;
}
