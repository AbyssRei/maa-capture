// Actual snapshot_from implementation with a simulated monitor provider.
#include "CaptureInternal.hpp"
#include <cstdio>
#include <cstring>

#if defined(_WIN32) || defined(__APPLE__)
namespace mws::detail {
std::optional<std::vector<MaaWSMonitorInfo>> platform_monitors(MaaWSError&) { return {}; }
}
#endif

int main() {
    MaaWSMonitorInfo monitor {};
    monitor.struct_size = sizeof(monitor);
    monitor.native_id = 7;
    monitor.identity_scope = MAA_WS_IDENTITY_SESSION;
    monitor.desktop_rect = {0, 0, 1920, 1080};
    monitor.scale_x = monitor.scale_y = 0;
    monitor.pixel_width = monitor.pixel_height = 0;
    monitor.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY |
                           MAA_WS_VALID_SCALE | MAA_WS_VALID_ROTATION;
    mws::copy_text(monitor.monitor_key, "test:monitor");
    int calls = 0;
    MaaWSError error {};
    auto result = mws::detail::snapshot_from([&](MaaWSError&) -> std::optional<std::vector<MaaWSMonitorInfo>> {
        ++calls; return std::vector {monitor};
    }, error);
    if (!result || result->items.size() != 1) return 1;
    auto& saved = result->items[0];
    std::printf("calls=%d error=%u width=%u height=%u scale_x=%g scale_y=%g valid_fields=0x%llx\n",
                calls, error.code, saved.pixel_width, saved.pixel_height, saved.scale_x, saved.scale_y,
                static_cast<unsigned long long>(saved.valid_fields));
    if (!(calls == 2 && error.code == MAA_WS_OK && !saved.pixel_width && !saved.pixel_height &&
          saved.scale_x == 0 && saved.scale_y == 0 && (saved.valid_fields & MAA_WS_VALID_SCALE) &&
          (saved.valid_fields & MAA_WS_VALID_GEOMETRY))) return 2;

    MaaWSMonitorInfo target = monitor;
    target.primary = 1;
    target.pixel_width = 1920; target.pixel_height = 1080;
    target.scale_x = target.scale_y = 1;
    mws::copy_text(target.monitor_key, "test:target");
    mws::copy_text(target.name, "target");
    MaaWSMonitorInfo other = target;
    other.primary = 0; other.native_id = 8; other.desktop_rect.x = 1920;
    mws::copy_text(other.monitor_key, "test:other");
    mws::copy_text(other.name, "other-before");
    const auto snapshot = [&](const MaaWSMonitorInfo& second) {
        return mws::detail::snapshot_from([&](MaaWSError&) -> std::optional<std::vector<MaaWSMonitorInfo>> {
            return std::vector {target, second};
        }, error);
    };
    const auto first = snapshot(other);
    const auto same = snapshot(other);
    mws::copy_text(other.name, "other-after");
    const auto changed = snapshot(other);
    if (!first || !same || !changed || first->items.size() != 2 || changed->items.size() != 2) return 3;
    const auto& a = first->items[0]; const auto& b = changed->items[0];
    const bool same_target = a.native_id == b.native_id && a.desktop_rect.x == b.desktop_rect.x &&
        a.desktop_rect.y == b.desktop_rect.y && a.desktop_rect.width == b.desktop_rect.width &&
        a.desktop_rect.height == b.desktop_rect.height && a.pixel_width == b.pixel_width && a.pixel_height == b.pixel_height &&
        std::strcmp(a.monitor_key, b.monitor_key) == 0 && std::strcmp(a.name, b.name) == 0;
    std::printf("two simulated monitors: stable_token=%d other_name_changed_token=%d target_unchanged=%d\n",
                first->layout_token == same->layout_token, first->layout_token != changed->layout_token, same_target);
    return first->layout_token == same->layout_token && first->layout_token != changed->layout_token && same_target ? 0 : 4;
}
