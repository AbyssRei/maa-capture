#include "CaptureInternal.hpp"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <cstdio>
#include <cstring>
#include <thread>
#include <future>
#include <functional>
#include "maa-capture/ScreencapMgr.h"
#include "WindowStateTransaction.hpp"
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
namespace mws {
struct ScreencapMgrTestAccess {
    static void add(ScreencapMgr& m, const char* key, std::shared_ptr<ScreencapBase> unit) { m.units_[key] = std::move(unit); }
};
}
struct FakeWindow : mws::detail::WindowStateOps {
    uint64_t style = 8;
    mws::detail::LayeredAttributes attrs {7, 3, 123};
    bool alive = true, minimized = true, restored = false, unreadable = false;
    int alpha_writes = 0, fail_alpha = 0, conflicts = 0, style_writes = 0;
    int minimize_calls = 0;
    bool fail_style_rollback = false, fail_minimize_once = false;
    bool valid() override { return alive; }
    bool read_style(uint64_t& out) override { out = style; return true; }
    bool write_style(uint64_t value) override {
        if (++style_writes > 1 && fail_style_rollback) return false;
        style = value; return true;
    }
    bool read_layered(mws::detail::LayeredAttributes& out) override { out = attrs; return !unreadable; }
    bool write_layered(const mws::detail::LayeredAttributes& value) override {
        if (++alpha_writes == fail_alpha) return false;
        attrs = value; return true;
    }
    bool show(bool value) override {
        if (value) {
            ++minimize_calls;
            if (std::exchange(fail_minimize_once, false)) return false;
        }
        minimized = value; return true;
    }
    bool user_restored() override { return restored; }
    bool conflict() override { ++conflicts; return false; }
};
struct FakeUnit : mws::ScreencapBase {
    int& active_count;
    int samples = 0, stops = 0, release_calls = 0, unbind_calls = 0, fail_sample = 0, delay_ms = 0;
    bool active = false, overlap = false, throws = false, pending_valid = true;
    bool fail_release = false, throw_release = false, throw_prepare = false, throw_bind = false, throw_unbind = false;
    mws::Image pixels {1, 1, 3};
    std::function<void()> entered, unbinding;
    bool cooperative = false;
    explicit FakeUnit(int& count) : active_count(count) { pixels.data[0] = 42; }
    std::optional<mws::CaptureFrame> screencap() override {
        if (!active) { overlap |= active_count != 0; ++active_count; active = true; }
        ++samples;
        if (entered) entered();
        if (throws) throw std::runtime_error("injected capture failure");
        if (samples == fail_sample) {
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "injected timeout", 0, 42, "sample-test");
            return {};
        }
        if (delay_ms) {
            const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(delay_ms);
            do {
                if (cooperative && operation_ && !operation_->check(error_)) return {};
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            } while(std::chrono::steady_clock::now()<until);
        }
        MaaWSFrameInfo info {}; info.struct_size = sizeof(info); info.target_type = MAA_WS_TARGET_CUSTOM;
        info.scope = MAA_WS_SCOPE_UNKNOWN; mws::copy_text(info.source_key, "test"); info.timestamp_ns = samples;
        // Provider-supplied native freshness claims must never escape Manager.
        return mws::CaptureFrame {pixels, info, {sizeof(MaaWSFrameSampleInfo),MAA_WS_SAMPLE_NEW,999,999,999,999}};
    }
    bool validate_pending_frame(const mws::CaptureFrame&) override { return pending_valid; }
    void enable_diagnostics(bool enabled) override {
        if (throw_prepare) {
            active = true;
            ++active_count;
            throw std::runtime_error("injected prepare failure");
        }
        ScreencapBase::enable_diagnostics(enabled);
    }
    void set_operation(std::shared_ptr<mws::CaptureOperation> operation) override {
        if (!operation) {
            ++unbind_calls;
            if (unbinding) unbinding();
        }
        ScreencapBase::set_operation(std::move(operation));
        if (operation_ ? throw_bind : throw_unbind) throw std::runtime_error("injected operation hook failure");
    }
    bool release_resources() override {
        ++release_calls;
        if (throw_release) throw std::runtime_error("injected release exception");
        if (fail_release) {
            error_ = mws::capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CAPTURE, "injected release failure", 0, 5, "test");
            return false;
        }
        inactive();
        return true;
    }
    void inactive() override { if (active) { --active_count; ++stops; active = false; } }
};
struct ProviderBackend : mws::TargetScreencapBase {
    ProviderBackend() : TargetScreencapBase(mws::CaptureTarget::wlr("test",0),mws::Method_Wlr) {}
    std::optional<mws::Image> capture_image() override {return mws::Image(2,3,3);}
};
static bool failed_apply_retry() {
    FakeWindow window;
    mws::detail::WindowStateTransaction transaction(1, 2, 2);
    window.fail_alpha = 1;
    window.fail_style_rollback = true;
    const bool first = transaction.apply(window);
    const bool retry = transaction.apply(window);
    const bool falsely_restored = retry && window.minimized;
    window.fail_style_rollback = false;
    const bool recovered = transaction.apply(window) && !window.minimized;
    const bool stopped = transaction.restore(window, true) && window.minimized && window.style == 8 && !transaction.modified();
    std::printf("lease retry: first=%d retry=%d falsely_restored=%d recovered=%d stopped=%d\n",
        first, retry, falsely_restored, recovered, stopped);
    return !first && !retry && !falsely_restored && recovered && stopped;
}

static bool failed_minimize_retry() {
    FakeWindow window;
    mws::detail::WindowStateTransaction transaction(1, 2, 2);
    if (!transaction.apply(window)) return false;
    window.fail_minimize_once = true;
    const bool first = transaction.restore(window, true);
    window.style |= 16; // Changes to unrelated bits still belong to the caller.
    const bool second = transaction.restore(window, true);
    std::printf("rollback retry: first=%d second=%d minimized=%d calls=%d style=%llu\n",
        first, second, window.minimized, window.minimize_calls, static_cast<unsigned long long>(window.style));
    return !first && second && window.minimized && window.minimize_calls == 2 && window.style == 24 && !transaction.modified();
}

static int repair_contracts() {
    using namespace mws;
    using detail::WindowStateTransaction;
    // macOS has no Wlr/PipeWire source resolver. Do not make a provider-only
    // geometry regression depend on a real ScreenCaptureKit desktop there.
#if !defined(__APPLE__)
    {
        ProviderBackend backend;auto frame=backend.screencap();
        CHECK(frame && frame->source.pixel_width==3 && backend.validate_pending_frame(*frame));
    }
#endif
    {
        FakeWindow w; WindowStateTransaction t(1, 2, 2);
        CHECK(t.apply(w) && w.style == 11 && !w.minimized);
        w.style |= 16;
        CHECK(t.restore(w, true) && w.style == 24 && w.minimized);
        CHECK(t.restore(w, true));
    }
    {
        FakeWindow w; w.style |= 1; const auto attributes = w.attrs; WindowStateTransaction t(1, 2, 2);
        CHECK(t.apply(w)); CHECK(t.restore(w, true)); CHECK(w.attrs == attributes && w.style == 9);
        w.fail_alpha = w.alpha_writes + 1;
        CHECK(!t.apply(w) && !t.modified() && w.style == 9 && w.attrs == attributes);
        w.unreadable = true;
        const auto writes = w.style_writes;
        CHECK(!t.apply(w) && w.style_writes == writes);
        w.unreadable = false; w.fail_alpha = 0; CHECK(t.apply(w));
        w.fail_alpha = w.alpha_writes + 1;
        CHECK(!t.restore(w,true) && t.modified());
        CHECK(t.restore(w,true) && w.attrs == attributes && w.style == 9);
    }
    {
        FakeWindow w; WindowStateTransaction t(1, 2, 2); CHECK(t.apply(w));
        w.restored = true; CHECK(t.observe(w)); CHECK(!w.minimized && w.style == 8 && !t.modified());
        w.restored = false; CHECK(t.apply(w)); w.attrs.alpha = 77;
        CHECK(!t.restore(w, true) && w.conflicts == 1 && w.attrs.alpha == 77);
        w.alive = false; const auto writes = w.style_writes;
        CHECK(!t.restore(w, true) && !t.modified() && writes == w.style_writes);
    }
    {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active); unit->fail_sample = 2;
        ScreencapMgr manager({CaptureTarget::custom("test")}); ScreencapMgrTestAccess::add(manager, "test", unit);
        CHECK(manager.connect() && unit->samples == 1);
        unit->pixels.data[0] = 99;
        auto frame = manager.screencap(); CHECK(frame && frame->image.data[0] == 42 && frame->source.timestamp_ns == 1);
        CHECK(frame->sample.flags==MAA_WS_SAMPLE_CONNECT_PENDING && frame->sample.sample_id==0 && frame->sample.sampled_at_ns==0);
        CHECK(!manager.screencap()); manager.inactive(); CHECK(active == 0);
        CHECK(manager.connect()); unit->pending_valid = false;
        auto fresh = manager.screencap(); CHECK(fresh && fresh->source.timestamp_ns == 4);
        manager.inactive(); CHECK(!manager.screencap());
    }
    {
        int active = 0;
        auto a = std::make_shared<FakeUnit>(active), b = std::make_shared<FakeUnit>(active), bad = std::make_shared<FakeUnit>(active);
        a->fail_sample = 2; b->delay_ms = 10; bad->throws = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        ScreencapMgrTestAccess::add(manager,"a",a); ScreencapMgrTestAccess::add(manager,"b",b); ScreencapMgrTestAccess::add(manager,"c",bad);
        CHECK(manager.connect() && manager.selected_unit_name() == "b");
        CHECK(!a->overlap && !b->overlap && !bad->overlap && active == 1 && a->stops == 2 && bad->stops == 1);
        auto frame = manager.screencap(); CHECK(frame && frame->source.timestamp_ns == 2 && b->samples == 2);
        manager.inactive(); CHECK(active == 0);
        CHECK(a->release_calls == 2 && b->release_calls == 2 && bad->release_calls == 1);
        CHECK(a->unbind_calls == 2 && b->unbind_calls == 3 && bad->unbind_calls == 1);
    }
    return 0;
}
static int manager_cleanup_contracts() {
    using namespace mws;
    int active = 0;
    auto first = std::make_shared<FakeUnit>(active), unvisited = std::make_shared<FakeUnit>(active);
    first->fail_sample = 1;
    first->fail_release = true;
    {
        ScreencapMgr manager({CaptureTarget::custom("test")});
        ScreencapMgrTestAccess::add(manager, "a", first);
        ScreencapMgrTestAccess::add(manager, "b", unvisited);
        CHECK(!manager.connect() && !manager.connected() && manager.selected_unit_name().empty());
        const auto& error = manager.last_error();
        CHECK(first->samples == 1 && first->release_calls == 1 && first->unbind_calls == 1);
        CHECK(unvisited->samples == 0 && unvisited->release_calls == 0 && unvisited->unbind_calls == 0);
        CHECK(error.code == MAA_WS_TIMEOUT && error.stage == MAA_WS_STAGE_CAPTURE && !std::strcmp(error.message, "injected timeout"));
        CHECK(error.native_code == 42 && !std::strcmp(error.native_domain, "sample-test"));
        CHECK(!manager.cancellation_handle()->request());
    }
    CHECK(first->release_calls == 1 && unvisited->release_calls == 0);
    for (bool fail_bind : {false, true}) {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active);
        unit->throw_bind = fail_bind;
        unit->throw_prepare = !fail_bind;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(!manager.connect() && !manager.connected() && active == 0);
        CHECK(manager.last_error().code == MAA_WS_INTERNAL_ERROR && manager.last_error().stage == MAA_WS_STAGE_CONNECT);
        CHECK(unit->samples == 0 && unit->release_calls == 1 && unit->unbind_calls == int(fail_bind));
        CHECK(!manager.cancellation_handle()->request());
        unit->throw_prepare = unit->throw_bind = false;
        CHECK(manager.connect() && manager.screencap());
    }
    {
        int active = 0;
        auto first = std::make_shared<FakeUnit>(active), other = std::make_shared<FakeUnit>(active);
        first->throw_release = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        ScreencapMgrTestAccess::add(manager, "a", first);
        ScreencapMgrTestAccess::add(manager, "b", other);
        CHECK(!manager.connect() && !manager.connected());
        CHECK(manager.last_error().code == MAA_WS_INTERNAL_ERROR && manager.last_error().stage == MAA_WS_STAGE_CONNECT);
        CHECK(first->release_calls == 1 && other->release_calls == 0);
        CHECK(!manager.connect() && first->samples == 1 && other->samples == 0 && first->release_calls == 1);
        CHECK(manager.last_error().code == MAA_WS_INVALID_STATE);
    }
    {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active);
        unit->fail_sample = 1;
        unit->throw_unbind = true;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(!manager.connect() && !manager.connected() && active == 0);
        CHECK(manager.last_error().code == MAA_WS_TIMEOUT && unit->release_calls == 1 && unit->unbind_calls == 1);
    }
    {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active);
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(manager.connect());
        unit->throw_unbind = true;
        CHECK(!manager.screencap() && !manager.connected() && active == 0);
        CHECK(manager.last_error().code == MAA_WS_INTERNAL_ERROR && manager.last_error().stage == MAA_WS_STAGE_CAPTURE);
        CHECK(unit->release_calls == 1 && unit->unbind_calls == 2);
    }
    {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active);
        unit->fail_sample = 2;
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(manager.connect() && manager.screencap());
        CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_TIMEOUT && manager.connected());
        unit->fail_release = true;
        CHECK(!manager.connect() && !manager.connected() && unit->samples == 2 && unit->release_calls == 1);
        const auto& error = manager.last_error();
        CHECK(error.code == MAA_WS_PERMISSION_DENIED && error.native_code == 5 && !std::strcmp(error.native_domain, "test"));
        manager.inactive();
        CHECK(unit->release_calls == 1);
    }
    {
        int active = 0;
        auto unit = std::make_shared<FakeUnit>(active);
        auto* provider = unit.get();
        ScreencapMgr manager({CaptureTarget::custom("test")});
        CHECK(manager.register_unit("test", MAA_WS_SCOPE_UNKNOWN, 0, unit));
        CHECK(manager.connect() && manager.screencap());
        const auto signal = manager.cancellation_handle();
        bool cancelled = false;
        unit->entered = [&, provider] { cancelled = signal->request(); provider->fail_release = true; };
        CHECK(!manager.screencap() && !manager.connected() && cancelled);
        CHECK(manager.last_error().code == MAA_WS_CANCELLED && unit->release_calls == 1 && unit->unbind_calls == 3);
        CHECK(!signal->request());
    }
    return 0;
}
static int enhancement_contracts() {
    using namespace mws;
    MaaWSError error{};CaptureOperation freshness;
    CaptureFrame frame{Image(1,1,3),{}};frame.sample.sampled_at_ns=capture_clock_ns();
    freshness.policy_flags=MAA_WS_POLICY_FRESH_ONLY;
    CHECK(freshness.accepts(frame,error));
    frame.sample.flags=MAA_WS_SAMPLE_REUSED;
    CHECK(!freshness.accepts(frame,error)&&error.code==MAA_WS_STALE_FRAME);
    freshness.policy_flags=0;freshness.max_sample_age_ns=1;frame.sample.sampled_at_ns=1;
    CHECK(!freshness.accepts(frame,error)&&error.code==MAA_WS_STALE_FRAME);
    frame.sample.sampled_at_ns=0;
    CHECK(!freshness.accepts(frame,error)&&error.code==MAA_WS_UNSUPPORTED_OPTION);
    freshness.deadline_ns=0;CHECK(!freshness.check(error)&&error.code==MAA_WS_DEADLINE_EXCEEDED);
    {
        int active=0;auto unit=std::make_shared<FakeUnit>(active);
        CaptureOptions options{CaptureTarget::custom("test")};options.policy.capture_timeout_ns=5000000;
        ScreencapMgr manager(options);ScreencapMgrTestAccess::add(manager,"test",unit);
        CHECK(manager.connect()&&manager.screencap());unit->delay_ms=20;
        CHECK(!manager.screencap()&&manager.last_error().code==MAA_WS_DEADLINE_EXCEEDED&&!manager.connected()&&active==0);
    }
    {
        int active=0;auto a=std::make_shared<FakeUnit>(active),b=std::make_shared<FakeUnit>(active);
        a->delay_ms=b->delay_ms=30;
        CaptureOptions options{CaptureTarget::custom("test")};options.policy.connect_timeout_ns=40000000;
        ScreencapMgr manager(options);ScreencapMgrTestAccess::add(manager,"a",a);ScreencapMgrTestAccess::add(manager,"b",b);
        CHECK(!manager.connect()&&manager.last_error().code==MAA_WS_DEADLINE_EXCEEDED&&active==0);
    }
    {
        int active=0;auto unit=std::make_shared<FakeUnit>(active);unit->delay_ms=20;
        CaptureOptions options{CaptureTarget::custom("test")};options.policy.first_frame_timeout_ns=1000000;
        ScreencapMgr manager(options);ScreencapMgrTestAccess::add(manager,"test",unit);
        CHECK(!manager.connect()&&manager.last_error().code==MAA_WS_DEADLINE_EXCEEDED&&active==0);
    }
    std::shared_ptr<CaptureCancellation> retained;
    {
        int active=0;auto unit=std::make_shared<FakeUnit>(active);unit->delay_ms=1000;unit->cooperative=true;
        ScreencapMgr manager({CaptureTarget::custom("test")});ScreencapMgrTestAccess::add(manager,"test",unit);
        retained=manager.cancellation_handle();CHECK(!retained->request());
        std::promise<void> entered;auto started=entered.get_future();unit->entered=[&]{entered.set_value();};
        auto connected=std::async(std::launch::async,[&]{return manager.connect();});
        started.wait();CHECK(retained->request());CHECK(!connected.get()&&manager.last_error().code==MAA_WS_CANCELLED&&active==0);
        unit->entered={};unit->delay_ms=0;CHECK(manager.connect()&&manager.screencap());
        CHECK(!retained->request()); // idle request does not poison a later call
    }
    CHECK(!retained->request());
    MaaWSMethodBehavior behavior{};behavior.struct_size=sizeof(behavior);
    CHECK(MaaWSGetMethodBehavior(Method_PrintWindow,&behavior,&error)&&(behavior.flags&MAA_WS_BEHAVIOR_NO_ACTIVATE)&&(behavior.flags&MAA_WS_BEHAVIOR_UNCANCELLABLE_CALLS));
    CHECK(MaaWSGetMethodBehavior(Method_ScreenDC,&behavior,&error)&&(behavior.flags&MAA_WS_BEHAVIOR_MAY_ACTIVATE));
    CHECK(!MaaWSGetMethodBehavior(3,&behavior,&error)&&error.code==MAA_WS_INVALID_ARGUMENT);
    static_assert(sizeof(MaaWSCapturePolicy) == 48 && offsetof(MaaWSCapturePolicy, max_native_sample_age_ns) == 16);
    static_assert(sizeof(MaaWSFrameSampleInfo) == 64 && offsetof(MaaWSFrameSampleInfo, protected_content_status) == 56);
    CHECK(!MaaWSManagerGetCancellationHandle(nullptr)&&!MaaWSCancelRequest(nullptr));MaaWSCancelHandleDestroy(nullptr);
    return 0;
}
static int unbind_interrupt(bool deadline, bool selected = false) {
    using namespace mws;
    int active = 0;
    auto unit = std::make_shared<FakeUnit>(active);
    auto untouched = std::make_shared<FakeUnit>(active);
    CaptureOptions options {CaptureTarget::custom("test")};
    if (deadline) {
        if (selected) options.policy.capture_timeout_ns = 200'000'000;
        else options.policy.connect_timeout_ns = 200'000'000;
    }
    ScreencapMgr manager(options);
    ScreencapMgrTestAccess::add(manager, "a", unit);
    if (selected) {
        CHECK(manager.connect() && manager.screencap());
    } else {
        ScreencapMgrTestAccess::add(manager, "b", untouched);
    }
    const int previous_unbinds = unit->unbind_calls;
    unit->throw_unbind = true;
    unit->fail_release = true;
    const auto signal = manager.cancellation_handle();
    bool interrupted = false;
    unit->unbinding = [&] {
        if (deadline) {
            // Wait out the actual operation budget, without changing its state.
            std::this_thread::sleep_until(std::chrono::steady_clock::now() + std::chrono::milliseconds(220));
            interrupted = true;
        } else {
            interrupted = signal->request();
        }
    };
    const bool succeeded = selected ? manager.screencap().has_value() : manager.connect();
    const bool connected = manager.connected();
    const auto error = manager.last_error();
    const bool cleared_selection = manager.selected_unit_name().empty();
    manager.inactive();
    if (unit->active) unit->inactive(); // Explicit fixture teardown: release was made to fail.
    const auto unbinds = unit->unbind_calls - previous_unbinds;
    std::printf("%s_unbind: deadline=%d interrupted=%d connected=%d code=%u stage=%u releases=%d unbinds=%d untouched=%d/%d/%d\n",
        selected ? "capture" : "candidate", deadline, interrupted, connected, error.code, error.stage,
        unit->release_calls, unbinds, untouched->samples, untouched->release_calls, untouched->unbind_calls);
    CHECK(interrupted && !succeeded && !connected && cleared_selection);
    CHECK(error.code == (deadline ? MAA_WS_DEADLINE_EXCEEDED : MAA_WS_CANCELLED));
    CHECK(error.stage == (selected ? MAA_WS_STAGE_CAPTURE : MAA_WS_STAGE_CONNECT));
    CHECK(unit->samples == (selected ? 2 : 1) && unit->release_calls == 1 && unbinds == 1);
    CHECK(untouched->samples == 0 && untouched->release_calls == 0 && untouched->unbind_calls == 0);
    CHECK(!signal->request());
    return 0;
}

static bool image_copy_contracts() {
    using namespace mws;
    unsigned char guarded[8] {1, 2, 3, 4, 5, 6, 0xee, 0xee};
    auto bgr = Image::wrap(1, 2, 3, guarded, 6);
    Image bgra(1, 2, 4);
    std::memset(bgra.data, 0x7b, 8);
    bgra.copy_to(bgr);
    const bool channels = guarded[0] == 1 && guarded[6] == 0xee && guarded[7] == 0xee;
    Image rows(3, 1, 3);
    for (int y = 0; y < 3; ++y) std::memset(rows.data + y * rows.step, y + 1, rows.step);
    auto source = rows.roi(0, 0, 1, 2), destination = rows.roi(0, 1, 1, 2);
    source.copy_to(destination);
    const bool overlap = rows.data[3] == 1 && rows.data[6] == 2;
    Image moved(std::move(rows));
    const bool moved_from = rows.empty() && !moved.empty();
    Image inplace(1, 1, 3);
    inplace.data[0] = 9; inplace.data[1] = 27; inplace.data[2] = 81;
    cvt_rgb_to_bgr(inplace, inplace);
    const bool converted = !inplace.empty() && inplace.data[0] == 81 && inplace.data[1] == 27 && inplace.data[2] == 9;
    unsigned char padded[12] {1, 2, 3, 0xee, 4, 5, 6, 0xee, 0xee, 0xee, 0xee, 0xee};
    auto strided = Image::wrap(2, 1, 3, padded, 4);
    const auto compact = strided.clone();
    const unsigned char expected[] {1, 2, 3, 4, 5, 6};
    const bool stride = compact.step == 3 && std::memcmp(compact.data, expected, sizeof(expected)) == 0;
    // Simulate accidental public header mutation with a backing array large
    // enough to observe the rejected access without an actual allocation overrun.
    strided.rows = 3;
    const bool bounded = strided.clone().empty() && strided.roi(0, 2, 1, 1).empty();
    std::printf("image copy: mixed=%d guard=%02x,%02x overlap=%d rows=%u,%u,%u moved_from=%d inplace=%d stride=%d bounded=%d\n",
        channels, guarded[6], guarded[7], overlap, moved.data[0], moved.data[3], moved.data[6], moved_from, converted, stride, bounded);
    return channels && overlap && moved_from && converted && stride && bounded;
}

static bool image_interface_contracts() {
    using namespace mws;
    // A strided ROI has no continuous pixel sequence: pointer iteration must be
    // refused instead of walking into the parent row's padding.
    Image parent(2, 4, 3);
    for (int y = 0; y < parent.rows; ++y)
        for (int x = 0; x < parent.cols; ++x) std::memset(parent.data + y * parent.step + x * 3, 10 * y + x, 3);
    auto view = parent.roi(1, 0, 2, 2);
    const bool roi_refused = !view.empty() && view.begin<Pixel3>() == nullptr && view.end<Pixel3>() == nullptr
        && view.at<Pixel3>(1, 1).b == 12;
    const Pixel3* first = parent.begin<Pixel3>();
    const bool continuous = first != nullptr && parent.end<Pixel3>() - first == 8 && first[4].b == 10
        && parent.begin<Pixel4>() == nullptr;
    // Scalar holds four values: a fill cannot represent five channels and must
    // leave the image untouched rather than read past the scalar.
    Image five(1, 1, 5);
    std::memset(five.data, 0x5a, 5);
    five.set_to(Scalar(11, 22, 33));
    unsigned char expected_five[5];
    std::memset(expected_five, 0x5a, sizeof(expected_five));
    const bool fill_refused = std::memcmp(five.data, expected_five, sizeof(expected_five)) == 0;
    Image four(1, 1, 4);
    four.set_to(Scalar(11, 22, 33));
    const bool fill_applied = four.data[0] == 11 && four.data[1] == 22 && four.data[2] == 33 && four.data[3] == 255;
    // An undeclared conversion code is an error; COLOR_NONE deliberately shares.
    Image source(1, 1, 3), unknown(1, 1, 3), shared, converted;
    source.data[0] = 1; source.data[1] = 2; source.data[2] = 3;
    cvt_color(source, unknown, static_cast<ColorConversionCode>(100));
    cvt_color(source, shared, COLOR_NONE);
    cvt_color(source, converted, COLOR_RGB2BGR);
    const bool dispatch = unknown.empty() && !unknown.data && shared.data == source.data
        && converted.data != source.data && converted.data[0] == 3 && converted.data[2] == 1;
    std::printf("image interface: roi_refused=%d continuous=%d fill_refused=%d fill_applied=%d dispatch=%d\n",
        roi_refused, continuous, fill_refused, fill_applied, dispatch);
    return roi_refused && continuous && fill_refused && fill_applied && dispatch;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "image-copy") == 0) return image_copy_contracts() ? 0 : 1;
    CHECK(image_copy_contracts());
    if (argc == 2 && std::strcmp(argv[1], "image-interface") == 0) return image_interface_contracts() ? 0 : 1;
    CHECK(image_interface_contracts());
    if (argc == 2 && std::strcmp(argv[1], "window-rollback") == 0) {
        const bool lease = failed_apply_retry();
        const bool minimize = failed_minimize_retry();
        return lease && minimize ? 0 : 1;
    }
    CHECK(failed_apply_retry());
    CHECK(failed_minimize_retry());
    if (argc == 2 && std::strcmp(argv[1], "candidate-cancel") == 0) return unbind_interrupt(false);
    if (argc == 2 && std::strcmp(argv[1], "candidate-deadline") == 0) return unbind_interrupt(true);
    if (argc == 2 && std::strcmp(argv[1], "capture-cancel") == 0) return unbind_interrupt(false, true);
    if (argc == 2 && std::strcmp(argv[1], "capture-deadline") == 0) return unbind_interrupt(true, true);
    CHECK(unbind_interrupt(false) == 0);
    CHECK(unbind_interrupt(true) == 0);
    CHECK(unbind_interrupt(false, true) == 0);
    CHECK(unbind_interrupt(true, true) == 0);
    CHECK(manager_cleanup_contracts() == 0);
    CHECK(repair_contracts() == 0);
    CHECK(enhancement_contracts() == 0);
    using namespace mws;
    MaaWSError e {}; e.struct_size = sizeof(e);
    MaaWSMethodCapabilities c {}; c.struct_size = sizeof(c);
    CHECK(MaaWSGetMethodCapabilities(MAA_WS_METHOD_SCREENDC, &c, &e) && c.scopes == MAA_WS_SCOPE_WINDOW);
    const auto previous = c;
    for (uint64_t invalid : {0ULL, 3ULL, 1ULL << 63}) {
        CHECK(!MaaWSGetMethodCapabilities(invalid, &c, &e) && e.code == MAA_WS_INVALID_ARGUMENT);
        CHECK(std::memcmp(&c, &previous, sizeof(c)) == 0);
    }
    auto t = CaptureTarget::custom("test");
    CHECK(validate_options({t,0},e)); CHECK(!validate_options({t,1},e));
    t.window_id = 1; CHECK(!validate_options({t,0},e));
    MaaWSMonitorInfo m {}; m.struct_size = sizeof(m); m.native_id = 42; m.primary = 1;
    m.identity_scope = MAA_WS_IDENTITY_PERSISTENT; m.desktop_rect = {-1920,-100,1920,1080};
    m.pixel_width = 1920; m.pixel_height = 1080; m.scale_x = m.scale_y = 1.25; m.rotation = 90;
    copy_text(m.name,"same name"); copy_text(m.monitor_key,"test:a");
    auto n = m; n.primary = 0; n.native_id = 43; copy_text(n.monitor_key,"test:b");
    int calls = 0;
    auto provider = [&](MaaWSError&) -> std::optional<std::vector<MaaWSMonitorInfo>> { ++calls; return calls % 2 ? std::vector{m,n} : std::vector{n,m}; };
    auto s = detail::snapshot_from(provider,e);
    CHECK(s && calls == 2 && s->items.size() == 2 && s->items[0].native_id == 42 && s->items[0].desktop_rect.x == -1920);
    const auto original = s->layout_token;
    m.scale_x = 2;
    CHECK(s->items[0].scale_x == 1.25); // immutable copy
    auto changed = detail::snapshot_from(provider,e); CHECK(changed && changed->layout_token != original);
    // Explicit empty vector must be distinguishable from provider failure.
    auto zero = detail::snapshot_from([](auto&) -> std::optional<std::vector<MaaWSMonitorInfo>> { return std::vector<MaaWSMonitorInfo>{}; },e);
    CHECK(zero && zero->items.empty());
    n.native_id = m.native_id;
    auto ambiguous = detail::snapshot_from(provider,e); CHECK(ambiguous && ambiguous->items[0].identity_scope == MAA_WS_IDENTITY_AMBIGUOUS);
    auto unstable = detail::snapshot_from([&](auto&) -> std::optional<std::vector<MaaWSMonitorInfo>> { m.desktop_rect.x += 1; return std::vector{m}; },e);
    CHECK(!unstable && e.code == MAA_WS_LAYOUT_CHANGED);
    auto failure = detail::snapshot_from([](auto& error) -> std::optional<std::vector<MaaWSMonitorInfo>> { error = capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_ENUMERATE, "test"); return {}; },e);
    CHECK(!failure && e.code == MAA_WS_PERMISSION_DENIED);
    Image pixels(2,3,3);
    CHECK(pixels.roi(-1,0,2,1).empty());
    CHECK(pixels.roi(1,1,INT32_MAX,1).empty());
    CHECK(Image::wrap(2,3,4,pixels.data,3).empty());
    auto invalid = CaptureTarget::custom("test");
    invalid.source_key[0] = char(0xff);
    CHECK(!validate_options({invalid,0},e) && e.code == MAA_WS_INVALID_ARGUMENT);
    MaaWSCaptureOptions options {}; options.struct_size = sizeof(options);
    static_assert(sizeof(MaaWSCaptureOptions) == 880 && offsetof(MaaWSCaptureOptions, policy) == 832 && sizeof(MaaWSFrameInfo) == 1584);
    options.target = CaptureTarget::custom("test");
    CHECK(!MaaWSManagerCreate(nullptr, &e) && e.code == MAA_WS_INVALID_ARGUMENT);
    options.struct_size = 832;
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_INVALID_ARGUMENT);
    options.struct_size = sizeof(options);
    options.reserved = 1;
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_INVALID_ARGUMENT);
    options.reserved = 0;
    options.policy.flags = 64;
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_INVALID_ARGUMENT);
    options.policy.flags = MAA_WS_POLICY_PIPEWIRE_CACHE;
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_UNSUPPORTED_OPTION);
    options.policy.flags = 0;
    options.policy.max_native_sample_age_ns = 1;
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_UNSUPPORTED_OPTION);
    options.policy = {};
    options.target = CaptureTarget::pipewire(-1, 1);
#if defined(__linux__) && MWS_PIPEWIRE_AVAILABLE
    {
        auto pipewire = MaaWSManagerCreate(&options, &e);
        CHECK(pipewire);
        if (pipewire) MaaWSManagerDestroy(pipewire);
    }
#elif defined(__linux__)
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_METHOD_UNAVAILABLE);
#else
    CHECK(!MaaWSManagerCreate(&options, &e) && e.code == MAA_WS_UNSUPPORTED_OPTION);
#endif
#if defined(__linux__) && MWS_PIPEWIRE_AVAILABLE
    CHECK(MaaWSManagerGetAvailableMethods() & MAA_WS_METHOD_PIPEWIRE);
#else
    CHECK(!(MaaWSManagerGetAvailableMethods() & MAA_WS_METHOD_PIPEWIRE));
#endif
#if defined(_WIN32)
    CHECK((MaaWSGetApiFeatures() & (MAA_WS_FEATURE_PIPEWIRE_CACHE | MAA_WS_FEATURE_PROTECTED_CONTENT | MAA_WS_FEATURE_NATIVE_SAMPLE_AGE))
          == (MAA_WS_FEATURE_PROTECTED_CONTENT | MAA_WS_FEATURE_NATIVE_SAMPLE_AGE));
#elif defined(__linux__) && MWS_PIPEWIRE_AVAILABLE
    CHECK((MaaWSGetApiFeatures() & (MAA_WS_FEATURE_PIPEWIRE_CACHE | MAA_WS_FEATURE_PROTECTED_CONTENT | MAA_WS_FEATURE_NATIVE_SAMPLE_AGE))
          == MAA_WS_FEATURE_PIPEWIRE_CACHE);
#else
    CHECK(!(MaaWSGetApiFeatures() & (MAA_WS_FEATURE_PIPEWIRE_CACHE | MAA_WS_FEATURE_PROTECTED_CONTENT | MAA_WS_FEATURE_NATIVE_SAMPLE_AGE)));
#endif
    CHECK(!MaaWSFrameGetSampleInfo(nullptr,nullptr));
    options.target = CaptureTarget::monitor("missing"); options.methods = MAA_WS_METHOD_GDI;
    auto handle = MaaWSManagerCreate(&options,&e);
    CHECK(!handle && (e.code == MAA_WS_METHOD_UNAVAILABLE || e.code == MAA_WS_UNSUPPORTED_OPTION));
    MaaWSFrameInfo a {}, b {}; a.native_id = b.native_id = 1; a.layout_before = 1; b.layout_before = 2;
    CHECK(!detail::same_source(a,b,e) && e.code == MAA_WS_LAYOUT_CHANGED);
    b.native_id = 2; CHECK(!detail::same_source(a,b,e) && e.code == MAA_WS_TARGET_CHANGED);
    std::puts("capture contracts: capabilities, target validation, topology and source changes OK");
}
