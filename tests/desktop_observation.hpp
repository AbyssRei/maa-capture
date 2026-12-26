#pragma once
#include "../include/maa-capture/CaptureTypes.h" // ABI-only; the synthetic target does not link the SDK.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>
#include <utility>

namespace observation {
enum class Mode { invalid, gdi, framepool, print, screen, roi, automatic, strict, minimized, soak, geometry, close, desktop_on, desktop_off };
inline Mode parse_mode(std::string_view name) {
    constexpr std::pair<std::string_view,Mode> modes[] = {
        {"--gdi",Mode::gdi}, {"--framepool",Mode::framepool}, {"--print",Mode::print}, {"--screen",Mode::screen},
        {"--roi",Mode::roi}, {"--auto",Mode::automatic}, {"--strict",Mode::strict}, {"--minimized",Mode::minimized},
        {"--soak",Mode::soak}, {"--geometry",Mode::geometry}, {"--close",Mode::close},
        {"--desktop-on",Mode::desktop_on}, {"--desktop-off",Mode::desktop_off}};
    for (auto [key,value] : modes) if (name == key) return value;
    return Mode::invalid;
}
inline bool authorized(int argc, const char* const* argv) {
    return argc == 3 && std::string_view(argv[2]) == "--confirm-dedicated-desktop" && parse_mode(argv[1]) != Mode::invalid;
}

// 0 verified, 77 inconclusive, 1 observed failure. Never mask an earlier failure.
enum class Verdict : int { verified = 0, failed = 1, inconclusive = 77 };
using enum Verdict;
constexpr int exit_code(Verdict value) { return static_cast<int>(value); }
constexpr Verdict combine(Verdict a, Verdict b) {
    if (a == failed || b == failed) return failed;
    return a == inconclusive || b == inconclusive ? inconclusive : verified;
}
inline std::optional<bool> expected_framepool(Mode mode) {
    if (mode == Mode::desktop_on) return true;
    if (mode == Mode::desktop_off) return false;
    return std::nullopt;
}

struct Counts {
    uint64_t handles = 0, gdi = 0;
    bool measured = false;
    Counts() = default;
    Counts(uint64_t h, uint64_t g, bool ok = true) : handles(h), gdi(g), measured(ok) {}
    bool valid() const { return measured; }
};
inline Verdict running_resources(Counts warm, Counts end) {
    if (!warm.valid() || !end.valid()) return inconclusive;
    // Preserve the existing running limits. A residual alone does not prove a leak.
    if ((end.handles > warm.handles && end.handles - warm.handles > 16) ||
        (end.gdi > warm.gdi && end.gdi - warm.gdi > 4)) return failed;
    return verified;
}
inline Verdict settled_resources(Counts baseline, Counts one, Counts three) {
    if (!baseline.valid()) return inconclusive;
    for (auto sample : {one, three}) {
        if (!sample.valid() || sample.handles > baseline.handles || sample.gdi > baseline.gdi) return inconclusive;
    }
    return verified;
}
struct ResourceSeries { Counts baseline, warm, end, settled1, settled2; };
inline Verdict resources(ResourceSeries series) {
    return combine(running_resources(series.warm, series.end),
                   settled_resources(series.baseline, series.settled1, series.settled2));
}
inline Verdict quiet_resources(Counts baseline, Counts immediate, Counts one, Counts three) {
    return immediate.valid() ? settled_resources(baseline, one, three) : inconclusive;
}

struct FocusEvidence {
    bool strict, target_activated, input_changed, control, restored;
    bool state_known = true;
};
inline Verdict focus(FocusEvidence e) {
    if (e.state_known && !e.restored) return failed;
    if (e.input_changed || !e.control) return inconclusive;
    if (e.strict && e.target_activated) return failed;
    return e.state_known ? verified : inconclusive;
}

inline bool style_known(intptr_t value, unsigned long error) { return value != 0 || error == 0; }
struct Sample { unsigned marker; uint64_t id, session, sampled; };
inline bool advanced(Sample first, Sample next, bool is_new) {
    return is_new && first.marker && next.marker > first.marker && first.id && next.id > first.id &&
           first.session && first.session == next.session && first.sampled && next.sampled > first.sampled;
}
struct Delivery {
    Sample sample;
    uint64_t delivered;
};
inline bool legal_delivery(Delivery frame) {
    const auto& s = frame.sample;
    return s.id && s.session && s.sampled && frame.delivered >= s.sampled;
}
inline bool legal_delivery(Delivery frame, uint64_t started, uint64_t returned) {
    return legal_delivery(frame) && started <= frame.delivered && frame.delivered <= returned;
}
inline bool connection_sample(Delivery frame, unsigned marker, uint32_t flags, uint64_t started, uint64_t returned) {
    // Use library sampling time, not delivery time or a backend-specific clock/session counter.
    return legal_delivery(frame) && flags == (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING) &&
           marker != 0 && frame.sample.marker == marker && started <= frame.sample.sampled && frame.sample.sampled <= returned;
}
inline bool advances_delivery(Delivery previous, Delivery next) {
    return legal_delivery(previous) && legal_delivery(next) && previous.delivered < next.delivered;
}
inline bool advances_sample(Delivery previous, Delivery next, bool is_new) {
    const auto& a = previous.sample;
    const auto& b = next.sample;
    return is_new && advances_delivery(previous,next) && a.session == b.session && a.id < b.id && a.sampled < b.sampled;
}
struct StreamSample {
    Delivery delivery;
    uint64_t native_time;
    uint32_t native_clock;
};
inline bool stream_progress(StreamSample previous, StreamSample next, bool reused) {
    const auto& a = previous.delivery.sample;
    const auto& b = next.delivery.sample;
    if (!advances_delivery(previous.delivery,next.delivery) || a.session != b.session) return false;
    // A timeout can reuse a newer cached sample that this observer never received as NEW.
    if (b.id != a.id) return b.id > a.id && b.sampled > a.sampled;
    return reused && b.sampled == a.sampled && b.marker == a.marker &&
        next.native_time == previous.native_time && next.native_clock == previous.native_clock;
}
inline constexpr unsigned marker_attempts = 4;
struct MarkerObservation {
    Delivery previous;
    unsigned attempts = 0;
    Verdict verdict = inconclusive;
    bool finished = false;
    unsigned expected_marker = 2;
    bool pending() const { return !finished && attempts < marker_attempts; }
    Verdict observe(Delivery next, bool is_new, Verdict contract) {
        if (!pending()) return verdict;
        ++attempts;
        if (contract == failed || !advances_sample(previous,next,is_new)) verdict = failed;
        else if (contract == verified) {
            if (!previous.sample.marker || previous.sample.marker != expected_marker-1) verdict = failed;
            else if (next.sample.marker == expected_marker) verdict = verified;
            else if (next.sample.marker != previous.sample.marker) verdict = failed;
        }
        finished = verdict != inconclusive || contract == inconclusive; // Missing evidence cannot be retried into a pass.
        previous = next;
        return verdict;
    }
};

enum class Geometry { matched, changed, unavailable };
inline std::string_view geometry_name(Geometry geometry) {
    switch (geometry) {
    case Geometry::matched: return "matched";
    case Geometry::changed: return "changed";
    case Geometry::unavailable: return "unavailable";
    }
    return "unavailable";
}
inline Verdict geometry_verdict(Geometry geometry) {
    return geometry == Geometry::changed ? failed : geometry == Geometry::unavailable ? inconclusive : verified;
}
inline Verdict connection_verdict(bool connected_to_expected_method, Geometry immediately_after) {
    return combine(connected_to_expected_method ? verified : failed,geometry_verdict(immediately_after));
}
inline Verdict occlusion(bool controlled, Geometry geometry, Verdict contract, Verdict pixels) {
    if (geometry == Geometry::changed || contract == failed) return failed;
    if (!controlled || geometry == Geometry::unavailable || contract == inconclusive) return inconclusive;
    return pixels;
}
inline Verdict occlusion(bool controlled, bool stationary, bool matched) {
    return occlusion(controlled, stationary ? Geometry::matched : Geometry::changed,
                     verified, matched ? verified : failed);
}

enum class OcclusionPixels { invalid, target, cover };
inline Verdict occlusion_read_contract(bool selected, uint32_t code) {
    if (!selected) return failed;
    // An uncontrolled fixture may stop generating updates. A missing read is
    // not independently a failure then, but explicit non-wait errors are.
    return code == MAA_WS_OK || code == MAA_WS_TIMEOUT || code == MAA_WS_DEADLINE_EXCEEDED ? verified : failed;
}
struct OcclusionObservation {
    MarkerObservation marker;
    bool visible;
    bool pending() const { return marker.pending(); }
    Verdict observe(bool controlled, Geometry geometry, Verdict contract, std::optional<Delivery> sample,
                    bool is_new, OcclusionPixels pixels) {
        if (!pending()) return marker.verdict;
        // A regression in a delivered sample is independent of fixture control.
        if (sample && !advances_sample(marker.previous,*sample,is_new)) contract = failed;
        const auto prerequisites = occlusion(controlled,geometry,contract,sample ? verified : failed);
        if (prerequisites != verified) {
            marker.finished = true;
            return marker.verdict = prerequisites;
        }
        const auto progress = marker.observe(*sample,is_new,pixels == OcclusionPixels::invalid ? failed : verified);
        if (progress != verified) return progress; // A legal old tag may still show the unoccluded target.
        if (visible) return marker.verdict = pixels == OcclusionPixels::cover ? verified : failed;
        return marker.verdict = pixels == OcclusionPixels::target ? verified : inconclusive;
    }
};

enum class Foreground { none, target, control, other };
inline Foreground foreground(bool present, bool is_target, bool is_control) {
    if (!present) return Foreground::none;
    return is_target ? Foreground::target : is_control ? Foreground::control : Foreground::other;
}
inline std::string_view foreground_name(Foreground value) {
    switch (value) {
    case Foreground::none: return "none";
    case Foreground::target: return "target";
    case Foreground::control: return "control";
    case Foreground::other: return "other";
    }
    return "none";
}
template<class State = int> struct ForegroundTransitions {
    std::optional<State> previous;
    bool change(State current) { return std::exchange(previous,current) != current; }
};
struct Box {
    int left, top, right, bottom;
    bool operator==(const Box&) const = default;
};
inline Geometry position(std::optional<Box> actual, Box expected) {
    return !actual ? Geometry::unavailable : *actual == expected ? Geometry::matched : Geometry::changed;
}
struct WindowGeometry {
    std::optional<Box> normal, window, client;
    bool minimized = false;
};
inline Verdict focus_geometry(const WindowGeometry& baseline, const WindowGeometry& current, bool allow_minimized) {
    auto compare = [](std::optional<Box> before, std::optional<Box> after) {
        return before ? geometry_verdict(position(after,*before)) : inconclusive;
    };
    const auto normal = compare(baseline.normal,current.normal);
    // Never compare the iconic placeholder with a normal window. A temporarily
    // restored window can still be compared with its pre-minimize geometry.
    if (current.minimized) return allow_minimized ? normal : failed;
    return combine(normal,combine(compare(baseline.window,current.window),compare(baseline.client,current.client)));
}
struct FocusGeometryObservation {
    WindowGeometry baseline;
    Verdict verdict = verified;
    Verdict observe(const WindowGeometry& current, bool require_restored = false) {
        const auto checkpoint = require_restored && current.minimized != baseline.minimized
            ? failed : focus_geometry(baseline,current,baseline.minimized);
        verdict = combine(verdict,checkpoint);
        return checkpoint;
    }
};
inline std::string_view release_phase(bool trial, bool connected) {
    return trial ? "trial_rollback" : connected ? "release" : "select_rollback";
}
inline bool frame_geometry(double x, double y, double width, double height, Box client) {
    return x == client.left && y == client.top && width == 320 && height == 240 &&
           width == client.right-client.left && height == client.bottom-client.top;
}
inline bool rect_matches(const MaaWSRect& r, Box box) {
    return r.x == box.left && r.y == box.top && r.width == double(box.right)-box.left && r.height == double(box.bottom)-box.top;
}
inline bool same_rect(const MaaWSRect& a, const MaaWSRect& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}
inline bool physical_desktop(uint32_t unit, uint32_t space, uint32_t axis) {
    return unit == MAA_WS_UNIT_PHYSICAL_PIXEL && space == MAA_WS_SPACE_DESKTOP && axis == MAA_WS_AXIS_X_RIGHT_Y_DOWN;
}
template<std::size_t N> std::string_view key_view(const char (&key)[N]) {
    const auto end = std::find(key,key+N,'\0');
    return end == key+N ? std::string_view{} : std::string_view(key,std::size_t(end-key));
}
struct ExpectedFrame {
    uint32_t target_type, scope;
    uint64_t methods, native_id, pid;
    std::string_view key;
    int width, height;
};
struct ImageShape { int cols, rows, channels; std::size_t stride; bool readable; };
struct FrameContract {
    bool method, identity_valid, identity, coordinates, geometry_valid, desktop, pixels, content, image, live_known;
    Verdict verdict() const {
        if (!(method && identity_valid && identity && coordinates && geometry_valid && desktop && pixels && content && image)) return failed;
        return live_known ? verified : inconclusive;
    }
};
inline FrameContract frame_contract(const MaaWSFrameInfo& f, ExpectedFrame e, ImageShape image, std::optional<Box> live) {
    const auto& d = f.desktop_rect;
    const auto& c = f.content_rect;
    return {
        (f.method & e.methods) != 0 && (f.method & (f.method-1)) == 0,
        (f.valid_fields & MAA_WS_VALID_IDENTITY) != 0,
        f.target_type == e.target_type && f.scope == e.scope && e.native_id && f.native_id == e.native_id &&
            f.process_id == e.pid && !e.key.empty() && key_view(f.source_key) == e.key,
        physical_desktop(f.coordinate_unit,f.coordinate_space,f.axis) && f.pixel_semantics == MAA_WS_PIXELS_NATIVE,
        (f.valid_fields & MAA_WS_VALID_GEOMETRY) != 0,
        std::isfinite(d.x) && std::isfinite(d.y) && d.width == e.width && d.height == e.height && (!live || rect_matches(d,*live)),
        f.pixel_width == uint32_t(e.width) && f.pixel_height == uint32_t(e.height),
        c.x == 0 && c.y == 0 && c.width == e.width && c.height == e.height,
        image.readable && image.cols == e.width && image.rows == e.height && image.channels == 3 && image.stride/3 >= std::size_t(e.width),
        bool(live),
    };
}
inline Verdict desktop_missing_frame(bool controlled, bool method_ok, uint32_t code) {
    // A lost fixture may stop driving output updates; unrelated errors still fail.
    const bool wait = code == MAA_WS_TIMEOUT || code == MAA_WS_DEADLINE_EXCEEDED;
    return !controlled && method_ok && wait ? inconclusive : failed;
}
struct OutputContract {
    bool monitor_valid, identity, geometry, layout;
    bool matches() const { return monitor_valid && identity && geometry && layout; }
};
inline OutputContract output_contract(const MaaWSFrameInfo& f, const MaaWSMonitorInfo& expected) {
    const auto& m = f.monitor;
    const auto key = key_view(expected.monitor_key);
    return {
        (f.valid_fields & MAA_WS_VALID_MONITOR) != 0,
        m.struct_size == sizeof(m) && (m.valid_fields & MAA_WS_VALID_IDENTITY) != 0 &&
            (m.identity_scope == MAA_WS_IDENTITY_PERSISTENT || m.identity_scope == MAA_WS_IDENTITY_SESSION) &&
            m.identity_scope == expected.identity_scope && m.index == expected.index && m.native_id != 0 && m.native_id == expected.native_id &&
            !key.empty() && key_view(m.monitor_key) == key,
        (m.valid_fields & MAA_WS_VALID_GEOMETRY) != 0 && (m.valid_fields & MAA_WS_VALID_ROTATION) != 0 &&
            (f.valid_fields & MAA_WS_VALID_ROTATION) != 0 && physical_desktop(m.coordinate_unit,m.coordinate_space,m.axis) &&
            same_rect(m.desktop_rect,expected.desktop_rect) && m.pixel_width == expected.pixel_width &&
            m.pixel_height == expected.pixel_height && m.rotation == expected.rotation && f.rotation == expected.rotation,
        expected.layout_token != 0 && m.layout_token == expected.layout_token &&
            f.layout_before == expected.layout_token && f.layout_after == expected.layout_token,
    };
}

// Capture only the centres of asymmetric probes. Values are the Win32 RGB byte layout,
// but the image reader must explicitly decode the actual BGR byte order.
struct Probe { int x, y; };
inline constexpr Probe direction_centres[] = {{2,2}, {13,3}, {3,13}, {12,14}};
inline constexpr uint32_t direction_colors[] = {0x1341d9, 0xc32e17, 0x5fc828, 0x21bbf1};
inline constexpr unsigned sequence_probes = 8;
inline constexpr Probe sequence_centre(unsigned i) { return {1+2*int(i), 8+int(i%2)}; }
inline Probe output_offset(Probe p, int width, int height) {
    return {int(int64_t(p.x)*width/16), int(int64_t(p.y)*height/16)};
}
inline constexpr uint32_t sequence_color(unsigned nibble) { return 0xcb3500u | (0x15u + 14u*nibble); }
inline constexpr uint32_t output_token(uint32_t index, unsigned epoch) { return 2*index + epoch; }
struct OutputPixels { bool direction; unsigned marker; };
template<class Pixel> OutputPixels output_pixels(Pixel pixel, int width, int height, uint32_t index) {
    bool direction = true, first = true, updated = true;
    for (unsigned i=0; i<4; ++i) {
        const auto p = output_offset(direction_centres[i],width,height);
        direction &= pixel(p.x,p.y) == direction_colors[i];
    }
    for (unsigned i=0; i<sequence_probes; ++i) {
        const auto p = output_offset(sequence_centre(i),width,height);
        const auto actual = pixel(p.x,p.y);
        first &= actual == sequence_color((output_token(index,1) >> (4*i)) & 15u);
        updated &= actual == sequence_color((output_token(index,2) >> (4*i)) & 15u);
    }
    return {direction,first ? 1u : updated ? 2u : 0u};
}
inline bool intersects(Box a, Box b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}
// Require a shared edge and enough room for the entire 320x240 client.
inline bool straddle(Box a, Box b, Box& out) {
    const int x = std::max(a.left, b.left), y = std::max(a.top, b.top);
    if ((a.right == b.left || b.right == a.left) && std::min(a.bottom,b.bottom)-y >= 240)
        out = {x-160,y,x+160,y+240};
    else if ((a.bottom == b.top || b.bottom == a.top) && std::min(a.right,b.right)-x >= 320)
        out = {x,y-120,x+320,y+120};
    else return false;
    return intersects(a,out) && intersects(b,out) && out.left >= std::min(a.left,b.left) &&
           out.right <= std::max(a.right,b.right) && out.top >= std::min(a.top,b.top) && out.bottom <= std::max(a.bottom,b.bottom);
}

struct Timing { uint64_t median, p95, maximum; };
inline Timing summary(std::vector<uint64_t> samples) {
    if (samples.empty()) return {};
    std::sort(samples.begin(), samples.end());
    const auto n = samples.size();
    return {samples[(n - 1) / 2], samples[(95 * n - 1) / 100], samples.back()};
}
}
