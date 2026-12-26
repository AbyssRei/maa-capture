// Construct, but never connect native providers. No HWND or display access.
#include "windows_manager_access.hpp"
#include <cstdio>

namespace {
using namespace mws;
struct Candidate final : ScreencapBase {
    uint64_t method, attempt = 0;
    explicit Candidate(uint64_t m) : method(m) {}
    std::optional<CaptureFrame> screencap() override {
        CaptureFrame f{Image(2,2,3),{}};
        f.source.method = method;
        f.sample.session_id = 1;
        f.sample.sample_id = ++attempt;
        f.sample.flags = MAA_WS_SAMPLE_NEW;
        f.sample.sampled_at_ns = capture_clock_ns();
        f.image.data[0] = static_cast<unsigned char>(attempt);
        return f;
    }
};
}
int main() {
    const auto t = CaptureTarget::window(42, MAA_WS_PLATFORM_WINDOWS, 123);
    ScreencapMgr mgr({t,Method_PrintWindow | Method_ScreenDC});
    auto& units = ScreencapMgrTestAccess::build_and_access_units(mgr);
    if (units.size()!=2 || !units.contains("PrintWindow") || !units.contains("ScreenDC")) return 1;
    for (auto bit : {Method_PrintWindow,Method_ScreenDC}) {
        auto& unit = units.at(method_name(bit));
        if (!unit || !factory_matches(bit,method_name(bit),*unit)) return 2;
    }
    // A miswired factory still passes the former presence check.
    if (factory_matches(Method_PrintWindow,"PrintWindow",*units.at("ScreenDC"))) return 3;
    for (auto bit : {Method_PrintWindow,Method_ScreenDC}) units.at(method_name(bit)) = std::make_shared<Candidate>(bit);
    if (!mgr.connect()) return 4;
    auto first = mgr.screencap();
    if (!first || first->source.frame_id != 1 || first->sample.sample_id != 2 || first->image.data[0] != 2) return 5;
    std::puts("wrong_factory=rejected delivery=1 sample=2 marker=2");
}
