// Actual Windows monitor enumeration and snapshot code with one API call
// intercepted. A switch failure is injected; all display queries are real.
#include "CaptureInternal.hpp"
#include "maa-capture/Windows/SafeWindows.hpp"
#include <shellscalingapi.h>
#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <string>

enum class Inject { none, enter, restore };
static Inject inject = Inject::none;
static int dpi_calls = 0;
static DPI_AWARENESS_CONTEXT WINAPI intercepted_dpi_switch(DPI_AWARENESS_CONTEXT context) {
    ++dpi_calls;
    if (inject == Inject::enter || (inject == Inject::restore &&
        AreDpiAwarenessContextsEqual(context, DPI_AWARENESS_CONTEXT_UNAWARE))) {
        SetLastError(ERROR_INVALID_PARAMETER); return nullptr;
    }
    return ::SetThreadDpiAwarenessContext(context);
}
#define SetThreadDpiAwarenessContext intercepted_dpi_switch
#include "../../source/Windows/MonitorSnapshot.cpp"
#undef SetThreadDpiAwarenessContext

int main() {
    const auto original = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    if (!original) return 77;
    struct Restore {
        DPI_AWARENESS_CONTEXT previous;
        ~Restore() { SetThreadDpiAwarenessContext(previous); }
    } restore {original};
    if (!AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), DPI_AWARENESS_CONTEXT_UNAWARE)) return 77;

    MaaWSError error {};
    inject = Inject::none; dpi_calls = 0;
    const auto control = mws::MonitorSnapshot::create(error);
    const int control_calls = dpi_calls;
    if (!control || control->items.empty()) {
        std::printf("Desktop precondition not met: code=%u message=%s\n", error.code, error.message);
        return 77;
    }
    if (control_calls != 4 || !AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), DPI_AWARENESS_CONTEXT_UNAWARE)) return 1;

    inject = Inject::enter; dpi_calls = 0;
    const auto failed_switch_snapshot = mws::MonitorSnapshot::create(error);
    const auto context_after = GetThreadDpiAwarenessContext();
    const bool is_unaware = AreDpiAwarenessContextsEqual(context_after, DPI_AWARENESS_CONTEXT_UNAWARE);
    if (!failed_switch_snapshot || failed_switch_snapshot->items.empty()) return 2;
    const auto& first = failed_switch_snapshot->items.front();
    const bool marked_physical = first.coordinate_unit == MAA_WS_UNIT_PHYSICAL_PIXEL &&
        (first.valid_fields & MAA_WS_VALID_GEOMETRY);
    std::printf("normal_calls=%d injected_failure_calls=%d snapshot_success=1 error=%u "
                "thread_unaware=%d physical_geometry_marked=%d size=%ux%u control_size=%ux%u\n",
        control_calls, dpi_calls, error.code, is_unaware, marked_physical,
        first.pixel_width, first.pixel_height, control->items.front().pixel_width, control->items.front().pixel_height);
    if (!(dpi_calls == 2 && error.code == MAA_WS_OK && is_unaware && marked_physical)) return 3;
    for (const auto& item : failed_switch_snapshot->items) {
        const auto match = std::find_if(control->items.begin(), control->items.end(),
            [&](const auto& candidate) { return candidate.native_id == item.native_id; });
        if (match == control->items.end()) {
            std::printf("unaware_display=%u control_missing=1\n", item.index);
            continue;
        }
        std::printf("display=%u unaware_rect=%.0f,%.0f,%.0f,%.0f physical_rect=%.0f,%.0f,%.0f,%.0f\n",
            item.index, item.desktop_rect.x, item.desktop_rect.y, item.desktop_rect.width, item.desktop_rect.height,
            match->desktop_rect.x, match->desktop_rect.y, match->desktop_rect.width, match->desktop_rect.height);
    }

    inject = Inject::restore; dpi_calls = 0;
    const auto failed_restore_snapshot = mws::MonitorSnapshot::create(error);
    const bool still_per_monitor = AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::printf("restore_failure_calls=%d snapshot_success=%d error=%u thread_left_per_monitor=%d\n",
        dpi_calls, bool(failed_restore_snapshot), error.code, still_per_monitor);
    return dpi_calls == 4 && failed_restore_snapshot && error.code == MAA_WS_OK && still_per_monitor ? 0 : 4;
}
