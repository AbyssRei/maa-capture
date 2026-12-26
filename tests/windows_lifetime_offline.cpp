// Link the real sample transaction to a controlled lifetime and resolver. No HWND or capture API.
#include "maa-capture/ScreencapBase.h"
#include "maa-capture/Windows/PseudoMinimizeHelper.h"
#include "CaptureInternal.hpp"
#include "windows_cancel_fixture.hpp"
#include "windows_source_fixture.hpp"
#include <cstdio>

namespace mws {
static bool alive = true;
static CaptureOperation* expire_on_loss = nullptr;
static CaptureCancellation* cancel_on_loss = nullptr;
PseudoMinimizeHelper::PseudoMinimizeHelper(HWND h) : hwnd_(h) {}
PseudoMinimizeHelper::~PseudoMinimizeHelper() = default;
bool PseudoMinimizeHelper::logically_minimized(HWND) { return false; }
bool PseudoMinimizeHelper::validate_window() {
    if (!alive && cancel_on_loss) cancel_on_loss->request();
    if (!alive && expire_on_loss) expire_on_loss->deadline_ns = 0;
    if (!alive) error_ = capture_error(MAA_WS_TARGET_CHANGED, MAA_WS_STAGE_CAPTURE, "lost lifetime");
    return alive;
}
bool detail::resolve_source(const CaptureTarget& t, MaaWSFrameInfo& i, uint64_t&, MaaWSError&) {
    stable_source(t,i);
    return true;
}
struct Reader final : TargetScreencapBase {
    explicit Reader(bool cache) : TargetScreencapBase(CaptureTarget::window(42,MAA_WS_PLATFORM_WINDOWS,123),MAA_WS_METHOD_PRINTWINDOW,cache) {}
    unsigned reads = 0;
    bool cached() const { return cached_frame_.has_value(); }
    std::optional<Image> capture_image() override {
        if (++reads == 2) alive = false;
        return Image(2,2,3);
    }
};
}
int exercise(bool cache, bool expire, bool cancel) {
    mws::alive = true;
    mws::Reader reader(cache);
    auto operation = std::make_shared<mws::CaptureOperation>();
    mws::CaptureCancellationTestAccess::arm(*operation);
    mws::cancel_on_loss = cancel ? operation->cancellation.get() : nullptr;
    reader.set_operation(operation);
    mws::expire_on_loss = expire ? operation.get() : nullptr;
    auto first = reader.screencap();
    if (!first || reader.cached() != cache) return 2;
    const auto second = reader.screencap();
    const auto e = reader.last_error();
    std::printf("delivered=%d cached=%d code=%u reads=%u\n",bool(second),reader.cached(),e.code,reader.reads);
    if (second || reader.cached() || e.code != (cancel ? MAA_WS_CANCELLED : expire ? MAA_WS_DEADLINE_EXCEEDED : MAA_WS_TARGET_CHANGED) || e.method != MAA_WS_METHOD_PRINTWINDOW) return 1;
    mws::cancel_on_loss = nullptr;
    mws::expire_on_loss = nullptr;
    reader.set_operation({});
    return reader.screencap() || reader.reads != 2 || first->image.empty() ? 3 : 0;
}
int main() {
    for (bool cache : {false,true}) for (bool expire : {false,true}) for (bool cancel : {false,true}) {
        if (int code = exercise(cache,expire,cancel)) return code;
    }
    return 0;
}
