// Advance the library clock only inside the final source validation. No OS source.
#include "windows_manager_access.hpp"
#include "windows_source_fixture.hpp"
#include "windows_cancel_fixture.hpp"
#include "CaptureInternal.hpp"
#include <cstdio>

namespace mws {
namespace {
constexpr uint64_t start = 1000, limit = 100;
uint64_t now;
enum class Path { connect, pending, fresh, replay, copy_new, copy_replay };
enum class Interrupt { none, cancel, deadline };
struct Delay {
    uint64_t age;
    Interrupt interrupt;
    bool armed = false;
    unsigned hits = 0;
    void apply(CaptureOperation& op) {
        if (!armed) return;
        armed = false;
        ++hits;
        now = start + age;
        if (interrupt == Interrupt::cancel) op.cancellation->request();
        if (interrupt == Interrupt::deadline) op.deadline_ns = now;
    }
} delay;
bool copy_path;
CaptureOperation* copied = nullptr;
}
uint64_t capture_clock_ns() { return now; }
void test_after_new_clone(CaptureOperation& op) { if (copy_path && delay.armed) copied = &op; }
void test_after_replay_clone(CaptureOperation& op) { if (copy_path && delay.armed) copied = &op; }
bool detail::resolve_source(const CaptureTarget& t, MaaWSFrameInfo& info, uint64_t&, MaaWSError&) {
    stable_source(t,info);
    if (copied) delay.apply(*std::exchange(copied,nullptr));
    return true;
}
namespace {
struct Reader final : TargetScreencapBase {
    Reader() : TargetScreencapBase(CaptureTarget::monitor("offline"),Method_DXGI_DesktopDup,true) {}
    bool timeout = false;
    std::shared_ptr<CaptureOperation> bound;
    void set_operation(std::shared_ptr<CaptureOperation> op) override {
        if (op) bound = op;
        ScreencapBase::set_operation(std::move(op));
    }
    bool validate_pending_frame(const CaptureFrame& f) override {
        const bool valid = TargetScreencapBase::validate_pending_frame(f);
        if (!operation_ && bound) delay.apply(*bound);
        return valid;
    }
    std::optional<Image> capture_image() override {
        if (timeout) {
            error_ = capture_error(MAA_WS_TIMEOUT,MAA_WS_STAGE_CAPTURE,"idle",method_);
            return {};
        }
        native_sampled_at_ns_ = detail::qpc_now_ns();
        return Image(2,2,3);
    }
};
bool check(Path path, uint64_t age, bool library, bool native, Interrupt interrupt) {
    now = start;
    copied = nullptr;
    delay = {age,interrupt};
    const bool direct = path == Path::copy_new || path == Path::copy_replay;
    copy_path = direct;
    const auto policy_age = library ? limit : 0;
    const uint64_t native_age = native ? 5'000'000'000 : 0;
    auto r = std::make_shared<Reader>();
    bool delivered;
    std::optional<CaptureFrame> output;
    MaaWSError error{};
    if (direct) {
        auto op = std::make_shared<CaptureOperation>();
        CaptureCancellationTestAccess::arm(*op);
        op->max_sample_age_ns = policy_age;
        op->max_native_sample_age_ns = native_age;
        r->set_operation(op);
        if (path == Path::copy_replay) {
            if (!r->screencap()) return false;
            r->timeout = true;
        }
        delay.armed = true;
        output = r->screencap();
        delivered = bool(output);
        error = r->last_error();
    } else {
        CaptureOptions options{CaptureTarget::monitor("offline"),Method_DXGI_DesktopDup};
        options.policy.max_sample_age_ns = policy_age;
        options.policy.max_native_sample_age_ns = native_age;
        ScreencapMgr manager(options);
        ScreencapMgrTestAccess::build_and_access_units(manager).at(method_name(Method_DXGI_DesktopDup)) = r;
        if (path != Path::connect && !manager.connect()) return false;
        if ((path == Path::fresh || path == Path::replay) && !manager.screencap()) return false;
        r->timeout = path == Path::replay;
        delay.armed = true;
        if (path == Path::connect) delivered = manager.connect();
        else {
            output = manager.screencap();
            delivered = bool(output);
        }
        error = manager.last_error();
    }
    const bool retry = path == Path::pending && native && library && age > limit;
    const auto expected = interrupt == Interrupt::cancel ? MAA_WS_CANCELLED : interrupt == Interrupt::deadline ? MAA_WS_DEADLINE_EXCEEDED :
                          library && age > limit && !retry ? MAA_WS_STALE_FRAME : MAA_WS_OK;
    const bool correct_sample = !output || (output->sample.sampled_at_ns == (retry ? now : start) &&
        (!retry || (output->sample.sample_id == 2 && output->sample.flags == MAA_WS_SAMPLE_NEW)) &&
        (direct || output->sample.delivered_at_ns == now));
    const bool ok = delay.hits == 1 && correct_sample && delivered == (expected == MAA_WS_OK) &&
        (delivered || (error.code == expected && error.method == Method_DXGI_DesktopDup &&
                       error.stage == (path == Path::connect ? MAA_WS_STAGE_CONNECT : MAA_WS_STAGE_CAPTURE)));
    if (!ok) std::fprintf(stderr,"path=%d age=%llu library=%d native=%d hits=%u delivered=%d code=%u expected=%u\n",
                          int(path),age,library,native,delay.hits,delivered,error.code,expected);
    return ok;
}
}
}
int main() {
    using namespace mws;
    unsigned total = 0, failures = 0;
    for (auto path : {Path::connect,Path::pending,Path::fresh,Path::replay,Path::copy_new,Path::copy_replay}) {
        for (bool library : {false,true}) for (bool native : {false,true}) {
            for (auto age : {limit,limit+1}) {
                ++total;
                failures += !check(path,age,library,native,Interrupt::none);
            }
        }
        for (auto interrupt : {Interrupt::cancel,Interrupt::deadline}) {
            ++total;
            failures += !check(path,limit+1,true,false,interrupt);
        }
    }
    std::printf("library_commit cases=%u failed=%u\n",total,failures);
    return failures ? 1 : 0;
}
