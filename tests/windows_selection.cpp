// Exercise Manager policy without capturing desktop pixels or activating a window.
#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/SafeWindows.hpp"
#include "CaptureInternal.hpp"
#include <cstdio>
#include <map>
#include <utility>

#include "windows_manager_access.hpp"
#ifdef MWS_SELECTION_REAL_WINDOW
#include "windows_owned_window.hpp"
#else
// Never operate on an HWND in the offline policy matrix.
namespace mws {
PseudoMinimizeHelper::PseudoMinimizeHelper(HWND h) : hwnd_(h) {}
PseudoMinimizeHelper::~PseudoMinimizeHelper() = default;
bool PseudoMinimizeHelper::logically_minimized(HWND) { return false; }
bool PseudoMinimizeHelper::validate_window() { return true; }
}
#endif

namespace {
using namespace mws;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%s:%d %s\n", __func__, __LINE__, #expr); return false; } } while (0)
constexpr uint64_t methods[] = {Method_GDI, Method_FramePool, Method_DXGI_DesktopDup, Method_DXGI_DesktopDup_Window, Method_PrintWindow, Method_ScreenDC};
constexpr uint64_t fp = MWS_FRAMEPOOL_AVAILABLE ? Method_FramePool : 0;
constexpr uint64_t visible = Method_DXGI_DesktopDup_Window | Method_ScreenDC;
constexpr uint64_t background = Method_GDI | Method_PrintWindow | fp;
constexpr uint64_t window_methods = visible | background;
constexpr uint64_t strict = MAA_WS_POLICY_STRICT_BACKGROUND;

bool inventory(const CaptureTarget& target, uint64_t supplied, bool is_strict) {
    const uint64_t available = target.type == MAA_WS_TARGET_WINDOW ? window_methods : Method_DXGI_DesktopDup;
    const auto expected = (supplied ? supplied : available) & (is_strict ? ~visible : ~uint64_t{0});
    const auto code = (supplied & ~available) ? MAA_WS_METHOD_UNAVAILABLE :
                      !expected ? MAA_WS_UNSUPPORTED_OPTION : MAA_WS_OK;
    MaaWSCaptureOptions options {sizeof(options)};
    options.target = target;
    options.methods = supplied;
    options.policy.flags = is_strict ? strict : 0;
    MaaWSError error {sizeof(error)};
    auto handle = MaaWSManagerCreate(&options, &error);
    const bool created = handle != nullptr;
    if (handle) MaaWSManagerDestroy(handle);
    CHECK(created == (code == MAA_WS_OK) && error.code == code);
    if (!created) {
        CHECK(error.stage == MAA_WS_STAGE_CREATE);
        return true;
    }

    // Inspect actual constructed builtins, not the policy helper's own result.
    ScreencapMgr manager({target, supplied, options.policy});
    const auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    size_t count = 0;
    for (auto bit : methods) {
        if (!(expected & bit)) continue;
        ++count;
        CHECK(units.contains(method_name(bit)) && units.at(method_name(bit)));
        CHECK(factory_matches(bit,method_name(bit),*units.at(method_name(bit))));
    }
    CHECK(units.size() == count);
    return true;
}

bool matrix(const CaptureTarget& window) {
    CHECK(MaaWSGetApiFeatures() & MAA_WS_FEATURE_STRICT_BACKGROUND);
    CHECK(MaaWSManagerGetAvailableMethods() == (window_methods | Method_DXGI_DesktopDup));
    for (auto bit : methods) {
        MaaWSMethodBehavior behavior {sizeof(behavior)};
        MaaWSError error {sizeof(error)};
        CHECK(MaaWSGetMethodBehavior(bit, &behavior, &error));
        const auto activation = behavior.flags & (MAA_WS_BEHAVIOR_MAY_ACTIVATE | MAA_WS_BEHAVIOR_NO_ACTIVATE);
        CHECK(activation == ((bit & visible) ? MAA_WS_BEHAVIOR_MAY_ACTIVATE : MAA_WS_BEHAVIOR_NO_ACTIVATE));
    }
    for (const auto& target : {window, CaptureTarget::monitor("owned-test-output")}) {
        for (bool is_strict : {false, true}) {
            for (uint64_t mask = 0; mask < 64; ++mask) CHECK(inventory(target, mask, is_strict));
            for (auto mask : {64ULL, 128ULL, 256ULL, (1ULL << 63) | 1}) CHECK(inventory(target, mask, is_strict));
        }
    }
    std::printf("selection create=272 behavior=6 auto=0x%llx strict=0x%llx\n", window_methods, background);
    return true;
}

struct Source {
    uint64_t id = 0;
    bool absent = false, crossing = false, change_during_read = false;
    unsigned reads = 0;
    bool change_identity = false;
} source;
}

// Synthetic geometry; only the opt-in close test uses a real HWND.
bool mws::detail::resolve_source(const CaptureTarget& t, MaaWSFrameInfo& info, uint64_t&, MaaWSError& error) {
    if (source.change_identity) {
        error = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "selection identity changed");
        return false;
    }
    if (source.absent || t.window_id != source.id || t.process_id != GetCurrentProcessId()) {
        error = capture_error(MAA_WS_TARGET_NOT_FOUND, MAA_WS_STAGE_CAPTURE, "selection source absent");
        return false;
    }
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = t.type;
    info.native_id = t.window_id;
    info.process_id = t.process_id;
    info.scope = MAA_WS_SCOPE_WINDOW;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.pixel_width = info.pixel_height = 2;
    info.valid_fields = MAA_WS_VALID_MONITOR | MAA_WS_VALID_GEOMETRY | MAA_WS_VALID_IDENTITY;
    info.monitor.struct_size = sizeof(info.monitor);
    info.monitor.desktop_rect = {-10, 0, 10, 10};
    info.desktop_rect = {source.crossing ? -1.0 : -2.0, 0, 2, 2};
    copy_text(info.source_key, "selection-owned");
    return true;
}

namespace {
// Replace readback only after validating which native units Manager built.
struct Probe final : TargetScreencapBase {
    explicit Probe(const CaptureTarget& t, uint64_t bit) : TargetScreencapBase(t, bit) {}
    unsigned connects = 0, captures = 0, stops = 0, entries = 0;
    std::optional<CaptureFrame> screencap() override {
        ++entries; // Count attempts rejected before capture_image, too.
        return TargetScreencapBase::screencap();
    }
    bool fail = false, wrong_policy = false;
    bool* reject_first_reopen = nullptr;
    uint64_t flags = 0;
    std::optional<Image> capture_image() override {
        ++source.reads;
        if (!operation_ || operation_->policy_flags != flags) wrong_policy = true;
        if (operation_ && operation_->stage == MAA_WS_STAGE_CONNECT) ++connects;
        else ++captures;
        const bool reject_reopen = connects == 2 && reject_first_reopen && std::exchange(*reject_first_reopen, false);
        if (fail || reject_reopen) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CAPTURE, "selection scripted read failure", method_);
            return {};
        }
        if (source.change_during_read) source.absent = true;
        Image image(2, 2, 3);
        image.data[0] = static_cast<unsigned char>(connects);
        return image;
    }
    void inactive() override { ++stops; }
};

bool selection(const CaptureTarget& target, uint64_t mask, uint64_t flags, uint64_t expected, uint64_t winner) {
    source = {target.window_id};
    CaptureOptions options {target, mask};
    options.policy.flags = flags;
    ScreencapMgr manager(options);
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    std::map<uint64_t, std::shared_ptr<Probe>> probes;
    for (auto bit : methods) {
        if (!(expected & bit)) continue;
        auto it = units.find(method_name(bit));
        CHECK(it != units.end());
        auto probe = std::make_shared<Probe>(target, bit);
        probe->flags = flags;
        probe->fail = bit != winner;
        it->second = probes[bit] = probe;
    }
    CHECK(units.size() == probes.size());
    CHECK(manager.connect() == bool(winner));
    if (!winner) {
        CHECK(!manager.connected() && manager.selected_unit_name().empty());
        CHECK(manager.last_error().code == MAA_WS_CAPTURE_FAILED);
    } else {
        CHECK(manager.selected_unit_name() == method_name(winner));
        auto first = manager.screencap();
        CHECK(first && first->sample.flags == (MAA_WS_SAMPLE_CONNECT_PENDING | MAA_WS_SAMPLE_NEW));
        CHECK(first->source.method == winner && first->source.native_id == target.window_id);
        const unsigned attempt = probes.size() > 1 ? 2 : 1;
        CHECK(first->image.data[0] == attempt && first->sample.sample_id == attempt);
        auto next = manager.screencap();
        CHECK(next && next->source.method == winner && next->source.native_id == target.window_id);
        CHECK(next->sample.flags == MAA_WS_SAMPLE_NEW && next->sample.sample_id > first->sample.sample_id);
        // Even a now-healthy alternative must not replace the selected method on a capture failure.
        for (auto& [bit, probe] : probes) probe->fail = bit == winner;
        CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_CAPTURE_FAILED);
        CHECK(manager.selected_unit_name() == method_name(winner));
    }
    manager.inactive();
    manager.inactive();
    CHECK(!manager.connected() && manager.selected_unit_name().empty());
    for (const auto& [bit, probe] : probes) {
        const unsigned attempts = 1 + (probes.size() > 1 && bit == winner);
        CHECK(!probe->wrong_policy && probe->connects == attempts && probe->stops == attempts);
        CHECK(probe->captures == (bit == winner ? 2u : 0u));
    }
    return true;
}

enum class Loss { absent, identity, crossing, during_read };
bool no_reselection(const CaptureTarget& target, uint64_t mask, bool background_only, uint64_t winner, Loss loss) {
    source = {target.window_id};
    CaptureOptions options{target,mask};
    options.policy.flags = background_only ? strict : 0;
    ScreencapMgr manager(options);
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    const auto expected = (mask ? mask : window_methods) & (background_only ? background : window_methods);
    std::map<uint64_t,std::shared_ptr<Probe>> probes;
    for (auto bit : methods) {
        if (!(expected & bit)) continue;
        auto probe = std::make_shared<Probe>(target,bit);
        probe->flags = options.policy.flags;
        probe->fail = bit != winner;
        units.at(method_name(bit)) = probes[bit] = probe;
    }
    CHECK(probes.size() > 1 && units.size() == probes.size());
    CHECK(manager.connect() && manager.selected_unit_name() == method_name(winner));
    auto first = manager.screencap();
    CHECK(first && first->source.method == winner && first->sample.sample_id == 2);
    for (auto& [bit, probe] : probes) probe->fail = false;
    source.absent = loss == Loss::absent;
    source.change_identity = loss == Loss::identity;
    source.crossing = loss == Loss::crossing;
    source.change_during_read = loss == Loss::during_read;
    const auto code = source.crossing ? MAA_WS_UNSUPPORTED_GEOMETRY :
                      source.change_identity ? MAA_WS_TARGET_CHANGED : MAA_WS_TARGET_NOT_FOUND;
    CHECK(!manager.screencap() && manager.last_error().code == code && manager.last_error().method == winner);
    CHECK(manager.selected_unit_name() == method_name(winner) && units.size() == probes.size());
    for (const auto& [bit,probe] : probes) {
        CHECK(!probe->wrong_policy && probe->entries == (bit == winner ? 3u : 1u));
        CHECK(probe->captures == unsigned(bit == winner && loss == Loss::during_read));
    }
    manager.inactive();
    return true;
}

// Both trials succeed. Reject whichever one Manager reopens first rather
// than relying on a particular order or the wall clock speed of a fixture.
bool reopen(const CaptureTarget& target) {
    source = {target.window_id};
    bool reject = true;
    CaptureOptions options {target, Method_GDI | Method_PrintWindow | visible};
    options.policy.flags = strict;
    ScreencapMgr manager(options);
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    CHECK(units.size() == 2 && units.contains("GDI") && units.contains("PrintWindow"));
    auto gdi = std::make_shared<Probe>(target, Method_GDI);
    auto print = std::make_shared<Probe>(target, Method_PrintWindow);
    for (auto& probe : {gdi, print}) {
        probe->flags = strict;
        probe->reject_first_reopen = &reject;
    }
    units.at("GDI") = gdi;
    units.at("PrintWindow") = print;
    CHECK(manager.connect() && !reject && gdi->connects == 2 && print->connects == 2);
    CHECK(!gdi->wrong_policy && !print->wrong_policy);
    const auto first = manager.screencap();
    CHECK(first && first->source.native_id == target.window_id && first->source.frame_id == 1);
    CHECK(first->image.data[0] == 2 && first->sample.sample_id == 2);
    CHECK(first->sample.flags == (MAA_WS_SAMPLE_CONNECT_PENDING | MAA_WS_SAMPLE_NEW));
    CHECK((first->source.method == Method_GDI && manager.selected_unit_name() == "GDI" && gdi->stops == 1 && print->stops == 2) ||
          (first->source.method == Method_PrintWindow && manager.selected_unit_name() == "PrintWindow" && gdi->stops == 2 && print->stops == 1));
    manager.inactive();
    CHECK(gdi->stops == 2 && print->stops == 2);
    return true;
}

#ifdef MWS_SELECTION_REAL_WINDOW
bool closed_window() {
    OwnedWindow window{CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,2,2,nullptr,nullptr,nullptr,nullptr)};
    CHECK(window.h);
    auto target = CaptureTarget::window(reinterpret_cast<uintptr_t>(window.h),MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId());
    source = {target.window_id};
    ScreencapMgr manager({target, Method_PrintWindow});
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    CHECK(units.size() == 1 && units.contains("PrintWindow"));
    units.at("PrintWindow") = std::make_shared<Probe>(target, Method_PrintWindow);
    CHECK(manager.connect() && source.reads == 1);
    CHECK(DestroyWindow(window.h));
    window.h = nullptr;
    // The resolver still says valid. The real lifetime guard must reject the HWND.
    CHECK(!manager.screencap() && source.reads == 1);
    CHECK(manager.last_error().code == MAA_WS_TARGET_NOT_FOUND || manager.last_error().code == MAA_WS_TARGET_CHANGED);
    return true;
}

#endif
bool invalidation(const CaptureTarget& target, uint64_t method) {
    source = {target.window_id};
    ScreencapMgr manager({target, method});
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    CHECK(units.size() == 1 && units.contains(method_name(method)));
    units.at(method_name(method)) = std::make_shared<Probe>(target, method);
    source.crossing = true;
    CHECK(!manager.connect() && manager.last_error().code == MAA_WS_UNSUPPORTED_GEOMETRY && !source.reads);
    source.crossing = false;
    CHECK(manager.connect() && source.reads == 1);
    source.absent = true;
    CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_TARGET_NOT_FOUND && source.reads == 1);
    source.absent = false;
    source.change_during_read = true;
    CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_TARGET_NOT_FOUND && source.reads == 2);
    source.change_during_read = source.absent = false;
    source.crossing = true;
    CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_UNSUPPORTED_GEOMETRY && source.reads == 2);
    CHECK(manager.selected_unit_name() == method_name(method));
    return true;
}
}

int main() {
#ifdef MWS_SELECTION_REAL_WINDOW
    return closed_window() ? 0 : 1;
#else
    const auto target = CaptureTarget::window(42,MAA_WS_PLATFORM_WINDOWS,GetCurrentProcessId());
    if (!matrix(target)) return 1;
    for (auto bit : methods) {
        if (!(window_methods & bit)) continue;
        if (!selection(target, bit, 0, bit, bit) || !selection(target, bit, 0, bit, 0) ||
            !selection(target, 0, 0, window_methods, bit)) return 1;
        if ((background & bit) && !selection(target, 0, strict, background, bit)) return 1;
    }
    for (auto loss : {Loss::absent,Loss::identity,Loss::during_read}) {
        if (!no_reselection(target,0,false,Method_PrintWindow,loss) ||
            !no_reselection(target,0,true,Method_GDI,loss)) return 1;
    }
    for (auto method : {Method_ScreenDC,Method_DXGI_DesktopDup_Window}) {
        if (!no_reselection(target,method | Method_PrintWindow,false,method,Loss::crossing)) return 1;
    }
    if (!reopen(target) ||
        !selection(target, visible | Method_PrintWindow, strict, Method_PrintWindow, Method_PrintWindow) ||
        !selection(target, Method_GDI | Method_ScreenDC, 0, Method_GDI | Method_ScreenDC, Method_ScreenDC) ||
        !invalidation(target, Method_ScreenDC) || !invalidation(target, Method_DXGI_DesktopDup_Window)) return 1;
    std::puts("selection fixed, auto, strict, subset, failed reads, rollback, stale source and crossing geometry passed");
    return 0;
#endif
}
