// Fixed upstream Manager methods with fake backends versus the actual local
// Manager with an injected provider; no upstream native backend is executed.
#include "maa-capture/ScreencapMgr.h"
#include "MaaUtils/SafeWindows.hpp"
#include "MaaUtils/Logger.h"
#undef LogFunc
#define LogFunc AuditLog()
#define LogTrace AuditLog()
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>

namespace cv { struct Mat {}; }
struct FakeBackend {
    int captures = 0, stops = 0;
    bool init() { return true; }
    std::optional<cv::Mat> screencap() { ++captures; return cv::Mat{}; }
    bool screencap(cv::Mat& image) { ++captures; image = {}; return true; }
    void inactive() { ++stops; }
};
struct FakeInput { void inactive() {} bool init() { return false; } };
constexpr int MaaLinuxScreencapMethod_Wlr = 1, MaaLinuxInputMethod_Wlr = 1;
#define DECLARE_MANAGER(ns) namespace ns { struct Manager { \
    bool connected_ = true; HWND hwnd_ = nullptr; \
    struct { int screencap_method = 0, input_method = 0; } config_; \
    std::shared_ptr<FakeBackend> screencap_ = std::make_shared<FakeBackend>(); \
    std::shared_ptr<FakeInput> background_keyboard_, mouse_, keyboard_, input_; \
    bool create_wl_client() { return true; } \
    bool create_screencap() { screencap_ = std::make_shared<FakeBackend>(); return true; } \
    bool create_input() { input_ = std::make_shared<FakeInput>(); return true; } \
    bool connect(); bool connected() const; bool screencap(cv::Mat&); bool inactive(); \
}; }
DECLARE_MANAGER(win_probe)
DECLARE_MANAGER(linux_probe)
DECLARE_MANAGER(mac_probe)
namespace custom_probe {
struct Callbacks { unsigned char (*inactive)(void*) = nullptr; };
struct Manager { Callbacks* controller_ = nullptr; void* controller_arg_ = nullptr; bool inactive(); };
struct Agent { Manager* control_unit_ = nullptr; bool handle_inactive(); };
}
#include "manager_inactive_extracted.inc"

struct LocalProvider final : mws::ScreencapBase {
    int captures = 0, stops = 0;
    bool fail = false;
    std::optional<mws::CaptureFrame> screencap() override {
        ++captures;
        if (fail) return {};
        MaaWSFrameInfo source{}; source.struct_size = sizeof(source); source.target_type = MAA_WS_TARGET_CUSTOM;
        source.scope = MAA_WS_SCOPE_UNKNOWN; std::strcpy(source.source_key, "test");
        return mws::CaptureFrame{mws::Image(1, 1, 3), source, {}};
    }
    bool release_resources() override { ++stops; return true; }
};
template<class Manager> bool check_upstream(const char* name, int expected_stops) {
    Manager manager; cv::Mat image;
    if (!manager.connected() || !manager.screencap(image) || !manager.inactive()) return false;
    const bool connected = manager.connected(), frame = manager.screencap(image);
    std::printf("%s after inactive: connected=%d capture=%d stops=%d calls=%d\n", name, connected, frame,
        manager.screencap_->stops, manager.screencap_->captures);
    return connected && frame && manager.screencap_->stops == expected_stops && manager.screencap_->captures == 2;
}
int main() {
    {
        bool value = false;
        custom_probe::Callbacks callbacks {[](void* arg) -> unsigned char { return *static_cast<bool*>(arg) ? 1 : 0; }};
        custom_probe::Manager upper {&callbacks, &value}; custom_probe::Agent agent {&upper};
        if (agent.handle_inactive()) return 8;
        value = true; if (!agent.handle_inactive()) return 9;
        callbacks.inactive = nullptr; if (!agent.handle_inactive()) return 10;
        std::puts("upper custom inactive: callback false and true reach ControllerAgent; missing callback succeeds");
    }
    if (!check_upstream<win_probe::Manager>("upper win", 1) || !check_upstream<linux_probe::Manager>("upper linux", 1)
        || !check_upstream<mac_probe::Manager>("upper mac", 0)) return 1;
    {
        linux_probe::Manager upper; cv::Mat image;
        const bool connected = upper.connect(), reported = upper.connected(), frame = upper.screencap(image);
        std::printf("upper linux input init failure: connect=%d connected=%d later_capture=%d calls=%d\n",
            connected, reported, frame, upper.screencap_ ? upper.screencap_->captures : -1);
        if (connected || reported || !frame || !upper.screencap_ || upper.screencap_->captures != 1) return 5;
    }
    {
        auto failed_provider = std::make_shared<LocalProvider>(); failed_provider->fail = true;
        mws::ScreencapMgr failed({mws::CaptureTarget::custom("test")});
        if (!failed.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, failed_provider) || failed.connect() || failed.connected()) return 6;
        const bool frame = bool(failed.screencap());
        std::printf("local provider init sample failure: connected=%d later_capture=%d error=%u calls=%d\n",
            failed.connected(), frame, failed.last_error().code, failed_provider->captures);
        if (frame || failed.last_error().code != MAA_WS_INVALID_STATE || failed_provider->captures != 1) return 7;
    }
    auto provider = std::make_shared<LocalProvider>();
    mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
    if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, provider) || !manager.connect() || !manager.screencap()) return 2;
    manager.inactive();
    bool connected = manager.connected(), frame = bool(manager.screencap());
    const auto error = manager.last_error().code;
    std::printf("local after inactive: connected=%d capture=%d error=%u stops=%d calls=%d\n", connected, frame, error, provider->stops, provider->captures);
    if (connected || frame || error != MAA_WS_INVALID_STATE || provider->stops != 1 || provider->captures != 1) return 3;
    if (!manager.connect() || !manager.screencap() || provider->captures != 2) return 4;
    std::puts("local reconnect permits capture using the same fake provider");
}
