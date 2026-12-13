// Verify the Manager's single-candidate first-frame behavior with an injected provider.
// The upstream comparison is a source analysis, not an execution of its native backend.
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <cstdio>
#include <cstring>
#include <memory>

class FakeProvider final : public mws::ScreencapBase {
public:
    explicit FakeProvider(int fail_on, bool fail_cleanup = false, bool silent_failure = false)
        : fail_on_(fail_on), fail_cleanup_(fail_cleanup), silent_failure_(silent_failure), image_(1, 1, 3) {}

    std::optional<mws::CaptureFrame> screencap() override {
        ++samples;
        if (samples == fail_on_) {
            if (!silent_failure_) error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "injected");
            return {};
        }
        MaaWSFrameInfo source{};
        source.struct_size = sizeof(source);
        source.target_type = MAA_WS_TARGET_CUSTOM;
        source.scope = MAA_WS_SCOPE_UNKNOWN;
        std::strcpy(source.source_key, "test");
        return mws::CaptureFrame{image_, source, {}};
    }

    bool release_resources() override {
        ++cleanups;
        if (!fail_cleanup_) return true;
        error_ = mws::capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CAPTURE, "injected cleanup failure");
        return false;
    }

    int samples = 0;
    int cleanups = 0;
private:
    int fail_on_;
    bool fail_cleanup_;
    bool silent_failure_;
    mws::Image image_;
};

static MaaWSBool silent_c_callback(void*, MaaWSFrameInput*, MaaWSError*) { return 0; }

class DirtyProvider final : public mws::ScreencapBase {
public:
    int samples = 0, cleanups = 0, dirty_samples = 0;
    bool dirty = false;
    std::optional<mws::CaptureFrame> screencap() override {
        ++samples;
        if (dirty) ++dirty_samples;
        MaaWSFrameInfo source{}; source.struct_size = sizeof(source); source.target_type = MAA_WS_TARGET_CUSTOM;
        source.scope = MAA_WS_SCOPE_UNKNOWN; std::strcpy(source.source_key, "test");
        return mws::CaptureFrame{mws::Image(1, 1, 3), source, {}};
    }
    bool release_resources() override {
        ++cleanups; dirty = true;
        error_ = mws::capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CAPTURE, "injected cleanup failure");
        return false;
    }
};

int main() {
    {
        auto unit = std::make_shared<FakeProvider>(1);
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit)) return 1;
        const bool connected = manager.connect();
        std::printf("first_fails connected=%d attempts=%d error=%u\n", connected, unit->samples, manager.last_error().code);
        if (connected || unit->samples != 1) return 2;
    }
    {
        auto unit = std::make_shared<FakeProvider>(2);
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit)) return 3;
        const bool connected = manager.connect();
        const bool retained = manager.screencap().has_value();
        const int after_retained = unit->samples;
        const bool later = manager.screencap().has_value();
        std::printf("second_fails connected=%d retained=%d attempts_after_retained=%d later=%d attempts_total=%d\n",
                    connected, retained, after_retained, later, unit->samples);
        if (!connected || !retained || after_retained != 1 || later || unit->samples != 2) return 4;
    }
    {
        auto unit = std::make_shared<FakeProvider>(1, true);
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit)) return 5;
        const bool connected = manager.connect();
        const auto error = manager.last_error();
        std::printf("capture_timeout_then_cleanup_failure connected=%d attempts=%d cleanups=%d error=%u\n",
                    connected, unit->samples, unit->cleanups, error.code);
        if (connected || unit->samples != 1 || unit->cleanups != 1 || error.code != MAA_WS_PERMISSION_DENIED) return 6;
    }
    {
        auto unit = std::make_shared<FakeProvider>(1, false, true);
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit) || manager.connect()) return 7;
        std::printf("silent_cpp_connect failure error=%u\n", manager.last_error().code);
        if (manager.last_error().code != MAA_WS_OK) return 8;
    }
    {
        auto unit = std::make_shared<FakeProvider>(2, false, true);
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit) || !manager.connect() || !manager.screencap()) return 9;
        if (manager.screencap() || manager.last_error().code != MAA_WS_OK) return 10;
        std::printf("silent_cpp_capture failure error=%u\n", manager.last_error().code);
    }
    {
        auto target = mws::CaptureTarget::custom("test");
        MaaWSCaptureOptions options{}; options.struct_size = sizeof(options); options.target = target;
        MaaWSError error{}; error.struct_size = sizeof(error);
        auto handle = MaaWSManagerCreate(&options, &error);
        if (!handle) return 11;
        MaaWSCustomScreencapCallbacks cb{}; cb.struct_size = sizeof(cb); cb.screencap = silent_c_callback;
        if (!MaaWSManagerRegisterCustomUnit(handle, "test", MAA_WS_SCOPE_UNKNOWN, 0, &cb, nullptr) || MaaWSManagerConnect(handle)) {
            MaaWSManagerDestroy(handle); return 12;
        }
        error.struct_size = sizeof(error);
        if (!MaaWSManagerGetLastError(handle, &error)) { MaaWSManagerDestroy(handle); return 13; }
        std::printf("silent_c_connect failure error=%u\n", error.code);
        MaaWSManagerDestroy(handle);
        if (error.code != MAA_WS_CAPTURE_FAILED) return 14;
    }
    {
        auto unit = std::make_shared<DirtyProvider>();
        mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
        if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit) || !manager.connect()) return 15;
        const bool reconnected = manager.connect();
        std::printf("direct reconnect after cleanup failure connected=%d cleanups=%d samples=%d dirty_samples=%d error=%u\n",
            reconnected, unit->cleanups, unit->samples, unit->dirty_samples, manager.last_error().code);
        if (!reconnected || unit->cleanups != 1 || unit->dirty_samples != 1 || unit->samples != 2) return 16;
        manager.inactive();
        const int stops = unit->cleanups;
        manager.inactive();
        if (unit->cleanups != stops) return 17;
        const bool after_inactive = manager.connect();
        std::printf("explicit inactive cleanup failure then reconnect connected=%d cleanups=%d samples=%d dirty_samples=%d\n",
            after_inactive, unit->cleanups, unit->samples, unit->dirty_samples);
        if (!after_inactive || unit->cleanups != stops || unit->samples != 3 || unit->dirty_samples != 2) return 18;
    }
}
