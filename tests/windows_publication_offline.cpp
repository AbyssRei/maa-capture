// Exercise real Manager and sample transactions, replacing only native inputs.
#include "windows_manager_access.hpp"
#include "CaptureInternal.hpp"
#include "windows_cancel_fixture.hpp"
#include "windows_source_fixture.hpp"
#include <cstdio>
namespace mws {
enum class Fault { none, lost, cancel, deadline, move, resize, layout, absent, identity };
enum class Path { connect, pending, fresh, replay };
static Fault geometry;
static bool alive;
static Fault during_check;
static void inject(Fault fault, CaptureOperation& op) {
    geometry = fault;
    if (fault == Fault::lost) alive = false;
    if (fault == Fault::deadline) op.deadline_ns = 0;
    if (fault == Fault::cancel) op.cancellation->request();
}
PseudoMinimizeHelper::PseudoMinimizeHelper(HWND h) : hwnd_(h) {}
PseudoMinimizeHelper::~PseudoMinimizeHelper() = default;
bool PseudoMinimizeHelper::logically_minimized(HWND) { return false; }
bool PseudoMinimizeHelper::validate_window() {
    if (!alive) error_ = capture_error(MAA_WS_TARGET_CHANGED,MAA_WS_STAGE_CAPTURE,"lease lost");
    return alive;
}
bool detail::resolve_source(const CaptureTarget& t, MaaWSFrameInfo& i, uint64_t&, MaaWSError& error) {
    stable_source(t,i);
    if (geometry == Fault::absent) {
        error = capture_error(MAA_WS_TARGET_NOT_FOUND,MAA_WS_STAGE_CAPTURE,"output gone");
        return false;
    }
    if (geometry == Fault::identity) ++i.native_id;
    if (geometry == Fault::move) i.desktop_rect.x = 1;
    if (geometry == Fault::resize) i.desktop_rect.width = i.pixel_width = 3;
    if (geometry == Fault::layout) i.layout_before = 2;
    i.monitor.desktop_rect = {0,0,10,10};
    i.valid_fields |= MAA_WS_VALID_MONITOR;
    return true;
}
static CaptureTarget target() { return CaptureTarget::window(42,MAA_WS_PLATFORM_WINDOWS,123); }
struct Reader final : TargetScreencapBase {
    explicit Reader(uint64_t method) : TargetScreencapBase(method == Method_DXGI_DesktopDup ? CaptureTarget::monitor("offline") : target(),method,true) {}
    bool timeout = false, lose_on_unbind = false;
    Fault on_unbind = Fault::none;
    bool cached() const { return cached_frame_.has_value(); }
    void set_operation(std::shared_ptr<CaptureOperation> op) override {
        if (op) last = op;
        if (!op && on_unbind != Fault::none) geometry = on_unbind;
        if (!op && lose_on_unbind) alive = false;
        ScreencapBase::set_operation(std::move(op));
    }
    bool validate_pending_frame(const CaptureFrame& frame) override {
        const bool result = TargetScreencapBase::validate_pending_frame(frame);
        if (!operation_ && during_check != Fault::none && last) inject(during_check,*last);
        return result;
    }
    std::shared_ptr<CaptureOperation> last;
    std::optional<Image> capture_image() override {
        if (!timeout) { native_sampled_at_ns_ = detail::qpc_now_ns(); return Image(2,2,3); }
        error_ = capture_error(MAA_WS_TIMEOUT,MAA_WS_STAGE_CAPTURE,"no update",method_);
        return {};
    }
};
static Fault after_clone, after_new;
void test_after_new_clone(CaptureOperation& op) { inject(after_new,op); }
void test_after_replay_clone(CaptureOperation& op) { inject(after_clone,op); }
static bool replay(uint64_t method, Fault fault) {
    alive = true;
    geometry = Fault::none;
    Reader r(method);
    auto op = std::make_shared<CaptureOperation>();
    CaptureCancellationTestAccess::arm(*op);
    r.set_operation(op);
    auto first = r.screencap();
    if (!first || !r.cached()) return false;
    r.timeout = true;
    after_clone = fault;
    auto next = r.screencap();
    const auto code = r.last_error().code;
    std::printf("replay method=%llu fault=%d delivered=%d code=%u cached=%d\n",method,int(fault),bool(next),code,r.cached());
    if (fault == Fault::none) return next && next->sample.flags == MAA_WS_SAMPLE_REUSED && next->sample.sample_id == first->sample.sample_id;
    const auto expected = fault >= Fault::move ? MAA_WS_LAYOUT_CHANGED : fault == Fault::lost ? MAA_WS_TARGET_CHANGED : fault == Fault::cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED;
    return !next && code == expected && !r.cached() && !first->image.empty();
}
static bool manager_replay(Fault fault) {
    alive = true;
    geometry = during_check = after_clone = Fault::none;
    ScreencapMgr manager({target(),Method_DXGI_DesktopDup_Window});
    auto r = std::make_shared<Reader>(Method_DXGI_DesktopDup_Window);
    ScreencapMgrTestAccess::build_and_access_units(manager).at(method_name(Method_DXGI_DesktopDup_Window)) = r;
    if (!manager.connect()) return false;
    auto first = manager.screencap();
    if (!first || !r->cached()) return false;
    r->timeout = true;
    after_clone = fault;
    auto next = manager.screencap();
    const auto code = manager.last_error().code;
    std::printf("manager_replay fault=%d delivered=%d code=%u cached=%d\n",int(fault),bool(next),code,r->cached());
    return !next && code == MAA_WS_LAYOUT_CHANGED && !r->cached() && !first->image.empty();
}
static bool unbind(Path stage, Fault fault) {
    alive = true;
    geometry = Fault::none;
    during_check = Fault::none;
    after_clone = Fault::none;
    ScreencapMgr manager({target(),Method_DXGI_DesktopDup_Window});
    auto r = std::make_shared<Reader>(Method_DXGI_DesktopDup_Window);
    ScreencapMgrTestAccess::build_and_access_units(manager).at(method_name(Method_DXGI_DesktopDup_Window)) = r;
    if (stage != Path::connect && !manager.connect()) return false;
    if (stage >= Path::fresh && !manager.screencap()) return false;
    r->timeout = stage == Path::replay;
    r->lose_on_unbind = true;
    during_check = fault;
    const bool success = stage != Path::connect ? bool(manager.screencap()) : manager.connect();
    const auto code = manager.last_error().code;
    std::printf("unbind stage=%d fault=%d success=%d code=%u\n",int(stage),int(fault),success,code);
    return !success && code == (fault == Fault::cancel ? MAA_WS_CANCELLED : fault == Fault::deadline ? MAA_WS_DEADLINE_EXCEEDED : MAA_WS_TARGET_CHANGED);
}
static unsigned source_error(Fault fault) {
    if (fault == Fault::absent) return MAA_WS_TARGET_NOT_FOUND;
    if (fault == Fault::identity) return MAA_WS_TARGET_CHANGED;
    return MAA_WS_LAYOUT_CHANGED;
}
static bool new_copy(uint64_t method, Fault fault) {
    alive = true;
    geometry = during_check = after_clone = after_new = Fault::none;
    Reader reader(method);
    reader.set_operation(std::make_shared<CaptureOperation>());
    const auto first = reader.screencap();
    if (!first || !reader.cached()) return false;
    after_new = fault;
    const auto rejected = reader.screencap();
    const auto code = reader.last_error().code;
    std::printf("new_copy method=%llu fault=%d delivered=%d cached=%d code=%u\n",method,int(fault),bool(rejected),reader.cached(),code);
    return !rejected && code == source_error(fault) && !reader.cached() && !first->image.empty();
}
static bool output_unbind(Path stage, Fault fault, bool strict, Fault interruption = Fault::none) {
    alive = true;
    geometry = during_check = after_clone = after_new = Fault::none;
    CaptureOptions options{CaptureTarget::monitor("offline"),Method_DXGI_DesktopDup};
    if (strict) options.policy.max_native_sample_age_ns = 5'000'000'000;
    ScreencapMgr manager(options);
    auto r = std::make_shared<Reader>(Method_DXGI_DesktopDup);
    ScreencapMgrTestAccess::build_and_access_units(manager).at(method_name(Method_DXGI_DesktopDup)) = r;
    if (stage != Path::connect && !manager.connect()) return false;
    if (stage >= Path::fresh && !manager.screencap()) return false;
    r->timeout = stage == Path::replay;
    r->on_unbind = fault;
    during_check = interruption;
    const bool success = stage == Path::connect ? manager.connect() : bool(manager.screencap());
    const auto e = manager.last_error();
    std::printf("output_unbind path=%d fault=%d strict=%d interrupt=%d success=%d code=%u\n",int(stage),int(fault),strict,int(interruption),success,e.code);
    if (fault == Fault::none) return success;
    const auto expected = interruption == Fault::cancel ? MAA_WS_CANCELLED :
                          interruption == Fault::deadline ? MAA_WS_DEADLINE_EXCEEDED : source_error(fault);
    return !success && e.code == expected && e.method == Method_DXGI_DesktopDup &&
           e.stage == (stage == Path::connect ? MAA_WS_STAGE_CONNECT : MAA_WS_STAGE_CAPTURE);
}
}
int main() {
    using namespace mws;
    bool ok = true;
    for (auto method : {Method_FramePool,Method_DXGI_DesktopDup_Window})
        for (auto f : {Fault::none,Fault::lost,Fault::cancel,Fault::deadline}) ok &= replay(method,f);
    for (auto f : {Fault::none,Fault::cancel,Fault::deadline}) ok &= replay(Method_DXGI_DesktopDup,f);
    for (auto method : {Method_FramePool,Method_DXGI_DesktopDup_Window,Method_DXGI_DesktopDup})
        for (auto f : {Fault::move,Fault::resize,Fault::layout}) ok &= replay(method,f);
    for (auto f : {Fault::move,Fault::resize,Fault::layout}) ok &= manager_replay(f);
    for (auto path : {Path::connect,Path::pending,Path::fresh,Path::replay}) {
        for (auto f : {Fault::none,Fault::cancel,Fault::deadline}) ok &= unbind(path,f);
        for (bool strict : {false,true}) {
            for (auto interruption : {Fault::cancel,Fault::deadline})
                ok &= output_unbind(path,Fault::absent,strict,interruption);
            for (auto f : {Fault::none,Fault::move,Fault::resize,Fault::layout,Fault::absent,Fault::identity})
                ok &= output_unbind(path,f,strict);
        }
    }
    for (auto method : {Method_FramePool,Method_DXGI_DesktopDup_Window,Method_DXGI_DesktopDup})
        for (auto f : {Fault::move,Fault::resize,Fault::layout,Fault::absent,Fault::identity}) ok &= new_copy(method,f);
    return ok ? 0 : 1;
}
