#include "windows_dxgi_fixture.hpp"
#include "CaptureInternal.hpp"
#include "maa-capture/ScreencapMgr.h"

namespace mws {
struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& m, const char* key, std::shared_ptr<ScreencapBase> unit) { m.units_[key] = std::move(unit); }
};
}
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

namespace {
// Keep the public wire values checked independently of the named constants
// used by the behavioral assertions below.
static_assert(MAA_WS_FEATURE_PROTECTED_CONTENT == 8192ULL);
static_assert(MAA_WS_PROTECTED_CONTENT_UNKNOWN == 0u);
static_assert(MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED == 1u);
static_assert(MAA_WS_PROTECTED_CONTENT_MASKED == 2u);
constexpr unsigned sequence_length = 100;
constexpr unsigned char expected_roi_blue = 2, secondary_roi_blue = 73;

// Every scene owns its whole native lifetime, including the staging texture.
// Check exact transaction counts after teardown, before resetting the fixture.
bool check_output_transactions(const char* scene, int attempts, int successful_maps, int sessions,
                               const OutputState* selected = nullptr) {
    const auto count = [&](int OutputState::*member) {
        return selected ? selected->*member : state.*member + state.secondary.*member;
    };
    const auto acquired = count(&OutputState::acquisitions), frames = count(&OutputState::released_frames);
    const auto resources = count(&OutputState::released_resources), textures = count(&OutputState::released_textures);
    const auto maps = count(&OutputState::maps), unmaps = count(&OutputState::unmaps);
    const auto duplicated = count(&OutputState::duplications), released = count(&OutputState::released_duplications);
    std::printf("%s: acquire=%d frame_release=%d resource_release=%d texture_release=%d map=%d unmap=%d "
                "duplication=%d/%d\n", scene, acquired, frames, resources, textures, maps, unmaps, released, duplicated);
    return acquired == attempts && frames == attempts && resources == attempts && textures == attempts + sessions &&
        maps == attempts && unmaps == successful_maps && duplicated == sessions && released == sessions;
}

bool check_transactions(const char* scene, int attempts, int successful_maps, int sessions) {
    std::printf("%s: device=%d/%d context_release=%d\n", scene, state.released_devices, state.devices, state.released_contexts);
    return check_output_transactions(scene, attempts, successful_maps, sessions) &&
        state.devices == sessions && state.released_devices == sessions && state.released_contexts == sessions;
}

void enable_two_outputs() {
    state.two_outputs = true;
    state.secondary.pixel[4] = secondary_roi_blue;
}

bool check_roi_frame(const char* step, const mws::DesktopDupWindowScreencap& roi,
                     const std::optional<mws::CaptureFrame>& frame, uintptr_t monitor, unsigned char blue, uint32_t status) {
    if (!frame) {
        std::fprintf(stderr, "%s: no frame for monitor %llu: code=%u %s\n", step,
                     static_cast<unsigned long long>(monitor), roi.last_error().code, roi.last_error().message);
        return false;
    }
    if (frame->source.monitor.native_id == monitor && frame->image.rows == 1 && frame->image.cols == 1 &&
        frame->image.data[0] == blue && frame->sample.protected_content_status == status &&
        frame->sample.flags == MAA_WS_SAMPLE_NEW && frame->sample.session_id) return true;
    std::fprintf(stderr, "%s: expected monitor=%llu blue=%u status=%u, got monitor=%llu image=%dx%d blue=%d status=%u flags=%u session=%llu\n",
                 step, static_cast<unsigned long long>(monitor), unsigned(blue), status,
                 static_cast<unsigned long long>(frame->source.monitor.native_id), frame->image.cols, frame->image.rows,
                 frame->image.data ? frame->image.data[0] : -1, frame->sample.protected_content_status,
                 frame->sample.flags, static_cast<unsigned long long>(frame->sample.session_id));
    return false;
}

bool check_output_switches(HWND hwnd, bool reverse_outputs, bool mask_a) {
    state = {};
    enable_two_outputs();
    state.reverse_outputs = reverse_outputs;
    state.window = WindowInput::valid_offset;
    state.masked = mask_a;
    state.secondary.masked = !mask_a;
    const auto a_status = mask_a ? MAA_WS_PROTECTED_CONTENT_MASKED : MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED;
    const auto b_status = mask_a ? MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED : MAA_WS_PROTECTED_CONTENT_MASKED;
    std::printf("ROI A->B->A: enumeration=%s A_status=%u B_status=%u\n", reverse_outputs ? "B,A" : "A,B", a_status, b_status);
    {
        mws::DesktopDupWindowScreencap roi(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(hwnd), MAA_WS_PLATFORM_WINDOWS));
        const auto first = roi.screencap();
        if (!check_roi_frame("first A", roi, first, monitor_id, expected_roi_blue, a_status) ||
            state.acquisitions != 1 || state.secondary.acquisitions != 0 ||
            state.duplications != 1 || state.secondary.duplications != 0) return false;

        // Only the resolved window moves; both outputs keep their own report and pixels.
        state.window_monitor = secondary_monitor;
        const auto second = roi.screencap();
        if (!check_roi_frame("A->B", roi, second, secondary_monitor_id, secondary_roi_blue, b_status) ||
            second->sample.session_id == first->sample.session_id || second->sample.sample_id <= first->sample.sample_id ||
            state.acquisitions != 1 || state.secondary.acquisitions != 1 ||
            state.released_duplications != 1 || state.secondary.released_duplications != 0) return false;

        state.window_monitor = monitor;
        const auto third = roi.screencap();
        if (!check_roi_frame("B->A", roi, third, monitor_id, expected_roi_blue, a_status) ||
            third->sample.session_id == first->sample.session_id || third->sample.session_id == second->sample.session_id ||
            third->sample.sample_id <= second->sample.sample_id) return false;
        if (!check_roi_frame("retained A", roi, first, monitor_id, expected_roi_blue, a_status) ||
            !check_roi_frame("retained B", roi, second, secondary_monitor_id, secondary_roi_blue, b_status)) return false;
    }
    return check_transactions("ROI A->B->A", 3, 3, 3) &&
        check_output_transactions("output A", 2, 2, 2, &state) &&
        check_output_transactions("output B", 1, 1, 1, &state.secondary);
}
}

bool mws::detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError&) {
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = target.type;
    info.scope = MAA_WS_SCOPE_SCREEN;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.native_id = monitor_id;
    info.pixel_width = info.pixel_height = 1;
    info.desktop_rect = {0, 0, 1, 1};
    if (target.type == MAA_WS_TARGET_WINDOW) {
        info.scope = MAA_WS_SCOPE_WINDOW;
        info.native_id = target.window_id;
        info.valid_fields = MAA_WS_VALID_MONITOR;
        info.monitor.native_id = reinterpret_cast<uintptr_t>(state.window_monitor);
        const bool secondary = state.window_monitor == secondary_monitor;
        info.desktop_rect = secondary ? MaaWSRect {11, 4, 1, 1} : MaaWSRect {-4, -3, 1, 1};
        info.monitor.desktop_rect = secondary ? MaaWSRect {10, 4, 2, 1} : MaaWSRect {-5, -3, 2, 1};
    }
    copy_text(info.source_key, "test");
    return true;
}

// Only the no-update and no-report inputs bypass acquisition; replay and
// publication still use the same native transaction as a successful DXGI read.
struct MaskOutput : mws::DesktopDupScreencap {
    bool idle = false, unreported = false;
    MaskOutput() : DesktopDupScreencap(mws::CaptureTarget::monitor("test"), mws::Method_DXGI_DesktopDup, true) {}
    std::optional<mws::Image> capture_image() override {
        if (idle) {
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "idle");
            return {};
        }
        if (unreported) return mws::Image(1, 1, 3);
        return DesktopDupScreencap::capture_image();
    }
};

int main() {
    state = {};
    {
        mws::DesktopDupScreencap capture(mws::CaptureTarget::monitor("test"));
        state.masked = TRUE;
        auto first = capture.screencap();
        state.masked = FALSE;
        auto next = capture.screencap();
        if (!first || !next) return 2;
        const bool feature = MaaWSGetApiFeatures() & MAA_WS_FEATURE_PROTECTED_CONTENT;
        std::printf("feature=%d TRUE=%u FALSE=%u\n", feature, first->sample.protected_content_status, next->sample.protected_content_status);
        CHECK(feature && first->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED &&
              next->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED);
    }
    CHECK(check_transactions("direct", 2, 2, 1));

    state = {};
    {
        state.discard_first = true;
        auto output = std::make_shared<MaskOutput>();
        mws::ScreencapMgr manager({mws::CaptureTarget::monitor("test"), mws::Method_DXGI_DesktopDup});
        mws::ScreencapMgrTestAccess::add(manager, mws::method_name(mws::Method_DXGI_DesktopDup), output);
        state.masked = TRUE;
        CHECK(manager.connect() && state.acquisitions == 2);
        state.masked = FALSE;
        output->idle = true;
        auto pending = manager.screencap();
        CHECK(pending && (pending->sample.flags & MAA_WS_SAMPLE_CONNECT_PENDING));
        MaaWSFrameSampleInfo saved {sizeof(saved)};
        CHECK(MaaWSFrameGetSampleInfo(&*pending, &saved) && saved.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED);
        auto replay = manager.screencap();
        CHECK(replay && replay->sample.flags == MAA_WS_SAMPLE_REUSED &&
              replay->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED &&
              replay->sample.sample_id == saved.sample_id && replay->sample.session_id == saved.session_id &&
              replay->sample.sampled_at_ns == saved.sampled_at_ns && replay->image.data[0] == pending->image.data[0]);
        CHECK(state.acquisitions == 2);
        output->idle = false;
        for (unsigned i = 0; i < sequence_length; ++i) {
            const bool masked = i % 2 != 0;
            state.masked = masked;
            state.pixel[0] = static_cast<unsigned char>(i);
            auto frame = manager.screencap();
            CHECK(frame && frame->image.data[0] == i && frame->sample.protected_content_status ==
                  (masked ? MAA_WS_PROTECTED_CONTENT_MASKED : MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED) &&
                  !frame->sample.reserved && !frame->sample.reserved2 && !frame->sample.native_sampled_at_ns);
        }
        output->unreported = true;
        auto unknown = manager.screencap();
        CHECK(unknown && unknown->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_UNKNOWN);
        CHECK(state.acquisitions == 2 + sequence_length);
        output->unreported = false;
        manager.inactive();
        CHECK(state.released_duplications == 1 && state.released_devices == 1 && state.released_contexts == 1);
        state.masked = FALSE;
        CHECK(manager.connect());
        auto fresh = manager.screencap();
        CHECK(fresh && fresh->sample.session_id != saved.session_id &&
              fresh->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED);
        CHECK(pending->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED);
        state.masked = TRUE;
        state.fail = Failure::map;
        CHECK(!manager.screencap());
        state.fail = Failure::none;
        state.masked = FALSE;
        fresh = manager.screencap();
        CHECK(fresh && fresh->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED);
        manager.inactive();
    }
    // Two warmup acquisitions, sequence, reconnect, failed map and recovery.
    CHECK(check_transactions("manager", sequence_length + 5, sequence_length + 4, 2));

    // Real hidden HWND for lifetime checks; output and crop APIs are fixtures.
    struct HiddenWindow {
        HWND handle = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
        ~HiddenWindow() { if (handle) DestroyWindow(handle); }
    } window_fixture;
    const auto hwnd = window_fixture.handle;
    CHECK(hwnd);
    // Cross both report polarities with both enumeration orders independently.
    bool switches_ok = true;
    for (const bool reverse_outputs : {false, true}) {
        for (const bool mask_a : {false, true}) switches_ok &= check_output_switches(hwnd, reverse_outputs, mask_a);
    }
    CHECK(switches_ok);

    state = {};
    enable_two_outputs();
    {
        mws::DesktopDupWindowScreencap roi(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(hwnd), MAA_WS_PLATFORM_WINDOWS));
        state.window = WindowInput::valid_offset;
        state.masked = TRUE;
        auto window = roi.screencap();
        CHECK(window && window->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED &&
              window->image.data[0] == expected_roi_blue);
        const auto original_session = window->sample.session_id;
        state.window = WindowInput::client_query;
        CHECK(!roi.screencap());
        state.window = WindowInput::valid_offset;
        state.masked = FALSE;
        window = roi.screencap();
        CHECK(window && window->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED &&
              window->image.data[0] == expected_roi_blue);
        state.window_monitor = secondary_monitor;
        state.secondary.masked = TRUE;
        window = roi.screencap();
        CHECK(check_roi_frame("ROI recovery A->B", roi, window, secondary_monitor_id, secondary_roi_blue,
                              MAA_WS_PROTECTED_CONTENT_MASKED) && window->sample.session_id != original_session);
    }
    CHECK(check_transactions("ROI", 4, 4, 2));
    CHECK(check_output_transactions("ROI recovery A", 3, 3, 1, &state));
    CHECK(check_output_transactions("ROI recovery B", 1, 1, 1, &state.secondary));
    std::printf("warmup pending replay sequence=%u unknown reconnect map ROI crop recovery and output switches passed\n", sequence_length);
    return 0;
}
