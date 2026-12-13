// Compare real C++ provider and C callback bridge using the native DLL.
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>

static MaaWSFrameInfo metadata(int mode) {
    MaaWSFrameInfo info {};
    info.struct_size = sizeof(info);
    info.target_type = MAA_WS_TARGET_CUSTOM;
    info.scope = MAA_WS_SCOPE_UNKNOWN;
    mws::copy_text(info.source_key, "test");
    if (mode == 1) info.reserved = 1;
    if (mode == 2) {
        info.valid_fields = MAA_WS_VALID_MONITOR;
        info.monitor.struct_size = sizeof(info.monitor);
        info.monitor.valid_fields = MAA_WS_VALID_GEOMETRY | MAA_WS_VALID_SCALE;
        info.monitor.desktop_rect = {0, 0, -1, 20};
        info.monitor.scale_x = std::numeric_limits<double>::quiet_NaN();
        info.monitor.scale_y = 0;
        info.monitor.reserved = 7;
    }
    return info;
}
struct CppProvider : mws::ScreencapBase {
    int mode;
    explicit CppProvider(int value) : mode(value) {}
    std::optional<mws::CaptureFrame> screencap() override {
        mws::Image image(1, 1, 3);
        image.data[0] = 1; image.data[1] = 2; image.data[2] = 3;
        return mws::CaptureFrame{std::move(image), metadata(mode)};
    }
};
struct CState { int mode; uint8_t pixels[3] {1, 2, 3}; };
static MaaWSBool capture(void* ctx, MaaWSFrameInput* out, MaaWSError*) {
    auto& state = *static_cast<CState*>(ctx);
    out->image = {sizeof(out->image), 1, 1, 3, 3, 3, state.pixels};
    out->info = metadata(state.mode);
    return 1;
}
struct Result { bool connected = false, delivered = false; uint32_t error = 0; MaaWSFrameInfo source {}; };
static Result cpp_result(int mode) {
    mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
    Result result;
    if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, std::make_shared<CppProvider>(mode))) return result;
    result.connected = manager.connect();
    if (result.connected) {
        auto frame = manager.screencap();
        if (frame) { result.delivered = true; result.source = frame->source; }
    }
    result.error = manager.last_error().code;
    return result;
}
static Result c_result(int mode) {
    MaaWSCaptureOptions options {};
    options.struct_size = sizeof(options); options.target = mws::CaptureTarget::custom("test");
    MaaWSError error {}; error.struct_size = sizeof(error);
    auto manager = MaaWSManagerCreate(&options, &error);
    Result result;
    if (!manager) return result;
    CState state {mode};
    MaaWSCustomScreencapCallbacks cb {}; cb.struct_size = sizeof(cb); cb.screencap = capture;
    if (!MaaWSManagerRegisterCustomUnit(manager, "test", MAA_WS_SCOPE_UNKNOWN, 0, &cb, &state)) {
        MaaWSManagerDestroy(manager); return result;
    }
    result.connected = MaaWSManagerConnect(manager);
    if (result.connected) {
        MaaWSFrameHandle frame = nullptr;
        if (MaaWSManagerScreencap(manager, &frame)) {
            result.source.struct_size = sizeof(result.source);
            result.delivered = MaaWSFrameGetInfo(frame, &result.source);
            MaaWSFrameDestroy(frame);
        }
    }
    error.struct_size = sizeof(error);
    MaaWSManagerGetLastError(manager, &error); result.error = error.code;
    MaaWSManagerDestroy(manager);
    return result;
}
int main() {
    for (int mode = 0; mode < 3; ++mode) {
        auto cpp = cpp_result(mode), c = c_result(mode);
        std::printf("mode=%d cpp_connected=%d cpp_delivered=%d cpp_error=%u c_connected=%d c_delivered=%d c_error=%u\n",
                    mode, cpp.connected, cpp.delivered, cpp.error, c.connected, c.delivered, c.error);
        if (mode == 0 && (!cpp.delivered || !c.delivered)) return 1;
        if (mode == 1 && (!cpp.delivered || cpp.source.reserved != 1 || c.connected || c.error != MAA_WS_SOURCE_MISMATCH)) return 2;
        if (mode == 2) for (const auto* result : {&cpp, &c}) {
            if (!result->delivered || !(result->source.valid_fields & MAA_WS_VALID_MONITOR) ||
                result->source.verification != MAA_WS_VERIFY_PROVIDER ||
                !(result->source.limitations & MAA_WS_LIMIT_PROVIDER_IDENTITY) ||
                !(result->source.monitor.valid_fields & MAA_WS_VALID_SCALE) ||
                !std::isnan(result->source.monitor.scale_x) || result->source.monitor.scale_y != 0 ||
                result->source.monitor.desktop_rect.width != -1 || result->source.monitor.reserved != 7) return 3;
        }
    }
    std::puts("C++ accepts nonzero frame reserved while C rejects it; both deliver the injected malformed monitor declaration.");
}
