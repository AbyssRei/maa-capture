// Original upstream Linux Manager methods and Wlr's original disconnected
// guard. Input, connection, Wlr constructor and remaining capture are fakes.
#include <cstdio>
#include <memory>
#include <string>
struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogError Log()
#define VAR(x) (x)
namespace cv { struct Mat {}; }
enum { MaaLinuxScreencapMethod_None, MaaLinuxScreencapMethod_Wlr, MaaLinuxScreencapMethod_PipeWire };
enum { MaaLinuxInputMethod_None, MaaLinuxInputMethod_Wlr, MaaLinuxInputMethod_UInput, MaaLinuxInputMethod_Libei };
int connection_calls = 0, connected_capture_calls = 0;
bool next_connection_result = false, roundtrip_failure = false;
struct FakeDisplay {};
int wl_display_roundtrip(FakeDisplay*) { return roundtrip_failure ? -1 : 0; }
struct WaylandClient {
    bool active = false;
    std::unique_ptr<FakeDisplay> display_;
    bool connect(const std::string&) {
        ++connection_calls; active = next_connection_result;
        if (active) display_ = std::make_unique<FakeDisplay>();
        return active;
    }
    bool connected() const { return active; }
    bool process_requests() const;
};
struct Screencap {
    virtual ~Screencap() = default;
    virtual bool init() { return true; }
    virtual bool screencap(cv::Mat&) = 0;
};
struct WlrScreencap : Screencap {
    explicit WlrScreencap(std::shared_ptr<WaylandClient> client) : client_(std::move(client)) {}
    std::shared_ptr<WaylandClient> client_;
    bool screencap(cv::Mat&) override;
    bool fake_connected_capture(cv::Mat&) { ++connected_capture_calls; return client_->process_requests(); }
};
struct NoneScreencap : Screencap { bool screencap(cv::Mat&) override { return false; } };
struct PipeWireScreencap : NoneScreencap { PipeWireScreencap(int, unsigned) {} };
struct Input { virtual ~Input() = default; virtual bool init() { return true; } };
struct NoneInput : Input {};
struct WlrInput : Input { explicit WlrInput(std::shared_ptr<WaylandClient>) {} };
struct UInput : Input { UInput(const std::string&, int, int) {} };
struct EiInput : Input { explicit EiInput(const std::string&) {} };
struct LinuxControlUnitMgr {
    struct Config {
        int screencap_method = MaaLinuxScreencapMethod_Wlr, input_method = MaaLinuxInputMethod_None;
        std::string wlr_socket_path, uinput_path, eis_socket_path;
        int pw_socket_fd = -1, uinput_screen_width = 0, uinput_screen_height = 0;
        unsigned pw_node_id = 0;
    } config_;
    bool connected_ = false;
    std::shared_ptr<WaylandClient> wl_client_;
    std::shared_ptr<Screencap> screencap_;
    std::shared_ptr<Input> input_;
    bool connect(); bool connected() const; bool screencap(cv::Mat&);
    bool create_screencap(); bool create_input(); bool create_wl_client();
};
#include "wlr_retry_extracted.inc"

bool initial_failure() {
    LinuxControlUnitMgr manager;
    cv::Mat image;
    next_connection_result = false;
    const bool first = manager.connect();
    next_connection_result = true;
    const bool second = manager.connect(), reports_connected = manager.connected(), capture = manager.screencap(image);
    const int calls_after_retry = connection_calls, captures_after_retry = connected_capture_calls;
    LinuxControlUnitMgr fresh;
    const bool fresh_connected = fresh.connect(), fresh_capture = fresh.screencap(image);
    std::printf("upstream model first=%d retry=%d reported_connected=%d capture=%d connection_calls_after_retry=%d fake_connected_capture_after_retry=%d fresh_connect=%d fresh_capture=%d total_connection_calls=%d\n",
        first, second, reports_connected, capture, calls_after_retry, captures_after_retry, fresh_connected, fresh_capture, connection_calls);
    return !first && second && reports_connected && !capture && calls_after_retry == 1 && captures_after_retry == 0 &&
        fresh_connected && fresh_capture && connection_calls == 2 && connected_capture_calls == 1;
}
bool established_failure() {
    connection_calls = connected_capture_calls = 0;
    next_connection_result = true; roundtrip_failure = false;
    LinuxControlUnitMgr manager; cv::Mat image;
    if (!manager.connect() || !manager.screencap(image)) return false;
    roundtrip_failure = true;
    const bool capture = manager.screencap(image), manager_connected = manager.connected();
    const bool client_connected = manager.wl_client_->connected();
    const bool reconnect = manager.connect(), connected_after_retry = manager.connected();
    const bool retry_capture = manager.screencap(image);
    const int retry_calls = connection_calls;
    roundtrip_failure = false;
    LinuxControlUnitMgr fresh;
    const bool fresh_connected = fresh.connect(), fresh_capture = fresh.screencap(image);
    std::printf("upstream established model: failed_capture=%d manager_connected=%d client_connected=%d reconnect=%d connected_after_retry=%d retry_capture=%d retry_connects=%d fresh_connected=%d fresh_capture=%d total_connects=%d\n",
        !capture, manager_connected, client_connected, reconnect, connected_after_retry, retry_capture, retry_calls,
        fresh_connected, fresh_capture, connection_calls);
    return !capture && manager_connected && client_connected && reconnect && connected_after_retry && !retry_capture &&
        retry_calls == 1 && fresh_connected && fresh_capture && connection_calls == 2;
}
int main() {
    return initial_failure() && established_failure() ? 0 : 1;
}
