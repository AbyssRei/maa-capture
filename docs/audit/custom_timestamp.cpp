// Compare real C++ provider and C callback bridge through the same native library.
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <cstdio>
#include <cstring>
#include <memory>

constexpr uint64_t sentinel = 123456789;

struct CppProvider : mws::ScreencapBase {
    uint64_t timestamp;
    explicit CppProvider(uint64_t value) : timestamp(value) {}
    std::optional<mws::CaptureFrame> screencap() override {
        mws::Image pixels(1, 1, 3);
        pixels.data[0] = 1; pixels.data[1] = 2; pixels.data[2] = 3;
        MaaWSFrameInfo info {}; info.struct_size = sizeof(info); info.target_type = MAA_WS_TARGET_CUSTOM;
        info.scope = MAA_WS_SCOPE_UNKNOWN; mws::copy_text(info.source_key, "test"); info.timestamp_ns = timestamp;
        return mws::CaptureFrame{std::move(pixels), info};
    }
};
struct CallbackState { uint64_t timestamp; uint8_t pixels[3] {1, 2, 3}; };
MaaWSBool capture(void* context, MaaWSFrameInput* out, MaaWSError*) {
    auto& state = *static_cast<CallbackState*>(context);
    out->image.struct_size = sizeof(out->image); out->image.width = out->image.height = 1;
    out->image.channels = 3; out->image.step = out->image.data_size = 3; out->image.data = state.pixels;
    out->info.struct_size = sizeof(out->info); out->info.target_type = MAA_WS_TARGET_CUSTOM;
    out->info.scope = MAA_WS_SCOPE_UNKNOWN; std::strcpy(out->info.source_key, "test");
    out->info.timestamp_ns = state.timestamp;
    return 1;
}
bool cpp_capture(uint64_t input, uint64_t& source, uint64_t& sampled) {
    mws::ScreencapMgr manager({mws::CaptureTarget::custom("test")});
    auto provider = std::make_shared<CppProvider>(input);
    if (!manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, provider) || !manager.connect()) return false;
    auto frame = manager.screencap();
    if (!frame) return false;
    source = frame->source.timestamp_ns; sampled = frame->sample.sampled_at_ns; return true;
}
bool c_capture(uint64_t input, uint64_t& source, uint64_t& sampled) {
    auto target = mws::CaptureTarget::custom("test");
    MaaWSCaptureOptions options {}; options.struct_size = sizeof(options); options.target = target;
    MaaWSError error {}; error.struct_size = sizeof(error);
    auto manager = MaaWSManagerCreate(&options, &error);
    if (!manager) return false;
    CallbackState state {input};
    MaaWSCustomScreencapCallbacks callbacks {}; callbacks.struct_size = sizeof(callbacks); callbacks.screencap = capture;
    bool ok = MaaWSManagerRegisterCustomUnit(manager, "test", MAA_WS_SCOPE_UNKNOWN, 0, &callbacks, &state) && MaaWSManagerConnect(manager);
    MaaWSFrameHandle frame = nullptr;
    if (ok) ok = MaaWSManagerScreencap(manager, &frame);
    MaaWSFrameInfo info {}; info.struct_size = sizeof(info);
    MaaWSFrameSampleInfo sample {}; sample.struct_size = sizeof(sample);
    if (ok) ok = MaaWSFrameGetInfo(frame, &info) && MaaWSFrameGetSampleInfo(frame, &sample);
    if (ok) { source = info.timestamp_ns; sampled = sample.sampled_at_ns; }
    if (frame) MaaWSFrameDestroy(frame);
    MaaWSManagerDestroy(manager);
    return ok;
}
int main() {
    bool ok = true;
    for (uint64_t input : {sentinel, uint64_t(0)}) {
        uint64_t cpp_source = 0, cpp_sampled = 0, c_source = 0, c_sampled = 0;
        if (!cpp_capture(input, cpp_source, cpp_sampled) || !c_capture(input, c_source, c_sampled)) return 2;
        std::printf("input=%llu cpp_timestamp=%llu c_timestamp=%llu cpp_sampled=%llu c_sampled=%llu\n",
            static_cast<unsigned long long>(input), static_cast<unsigned long long>(cpp_source),
            static_cast<unsigned long long>(c_source), static_cast<unsigned long long>(cpp_sampled),
            static_cast<unsigned long long>(c_sampled));
        ok &= cpp_sampled == 0 && c_sampled == 0 && c_source != 0;
        ok &= input ? cpp_source == input && c_source != input : cpp_source != 0;
    }
    return ok ? 0 : 1;
}
