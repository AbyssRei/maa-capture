// Play the same finite event script against both blob-checked backend paths.
// PipeWire, SPA parsing, mapping, and the upstream Mat implementation are shims.
#include "maa-capture/Image.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogInfo Log()
#define LogWarn Log()
#define LogError Log()
#define VAR(x) (x)

using mws::Image;
using mws::COLOR_NONE;
namespace cv {
struct Mat {
    Image image;
    uint8_t* data = nullptr;
    bool empty() const { return image.empty(); }
    void create(int h, int w, int channels) {
        if (image.empty() || image.rows != h || image.cols != w || image.channels() != channels) image = Image(h, w, channels);
        data = image.data;
    }
    uint8_t* ptr(int row) { return data + row * image.step; }
};
static void cvtColor(const Mat& source, Mat& dest, int) {
    mws::cvt_color(source.image, dest.image, mws::COLOR_RGB2BGR);
    dest.data = dest.image.data;
}
}
#define CV_8UC(channels) (channels)

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, Bgr, Rgb, Unsupported };
enum pw_stream_state { PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, PW_STREAM_STATE_UNCONNECTED };
constexpr uint32_t PW_ID_CORE = 0, SPA_PARAM_Format = 1;
struct SpaFormatInfo { int channels = 3, cv_conversion = -1; mws::ColorConversionCode conversion = COLOR_NONE; };
static const SpaFormatInfo* spa_format_info(spa_video_format format) {
    static const SpaFormatInfo bgr, rgb {3, 1, mws::COLOR_RGB2BGR};
    return format == Bgr ? &bgr : format == Rgb ? &rgb : nullptr;
}
struct spa_pod { uint32_t width, height; spa_video_format format; };
static void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) {
    w = p->width; h = p->height; f = p->format;
}
struct spa_chunk { int32_t stride; };
struct spa_data { spa_chunk* chunk; void* data; };
struct spa_buffer { uint32_t n_datas; spa_data* datas; };
struct pw_buffer { spa_buffer* buffer; };
struct ScopedBufferMap {
    void* data;
    ScopedBufferMap(const spa_data& d, size_t) : data(d.data) {}
    void* ptr() const { return data; }
};

struct Scenario;
enum Event { Frame, Timeout, WaitError, NoFormat, RgbFormat, BadFormat, Drop, DropThenFrame, FrameThenDrop, BadTail };
struct Input {
    std::string_view name;
    std::vector<Event> events;
    int activation_rc = 0, requeue_rc = 0;
    bool pause = false;
    bool init_success = false;
};
struct Observation {
    bool delivered = false;
    std::array<uint8_t, 3> pixel {};
    bool connected = true, wanted = false;
    int timeout_streak = 0, signals = 0, waits = 0, return_calls = 0, return_errors = 0, inits = 0, activations = 0, deactivations = 0;
    bool operator==(const Observation&) const = default;
};

struct pw_thread_loop {
    Scenario* scenario = nullptr;
    void (*dispatch)(void*, Scenario&, Event) = nullptr;
    void* backend = nullptr;
};
struct pw_stream { Scenario* scenario = nullptr; };
struct Scenario {
    const Input& input;
    Observation observed;
    size_t cursor = 0, queue_cursor = 0;
    std::array<uint8_t, 3> bytes {9, 27, 81};
    spa_chunk chunk {3};
    spa_data data {&chunk, bytes.data()};
    spa_buffer spa {1, &data}, malformed {0, nullptr};
    pw_buffer buffer {&spa}, bad {&malformed};
    std::array<pw_buffer*, 2> queue {};
    size_t queue_length = 0;
    explicit Scenario(const Input& in) : input(in) {}
    void supply(bool bad_tail) {
        queue = {&buffer, &bad};
        queue_cursor = 0;
        queue_length = bad_tail ? 2 : 1;
    }
};
static int pw_thread_loop_timed_wait(pw_thread_loop* loop, int) {
    auto& s = *loop->scenario;
    ++s.observed.waits;
    if (s.cursor == s.input.events.size()) throw std::logic_error("missing terminal wait event");
    const auto event = s.input.events[s.cursor++];
    if (event == Timeout) return -ETIMEDOUT;
    if (event == WaitError) return -EIO;
    loop->dispatch(loop->backend, s, event);
    return 0;
}
static void pw_thread_loop_signal(pw_thread_loop* loop, bool) { ++loop->scenario->observed.signals; }
static int pw_stream_set_active(pw_stream* stream, bool flag) {
    auto& s = *stream->scenario;
    if (!flag) {
        ++s.observed.deactivations;
        return 0;
    }
    ++s.observed.activations;
    return s.input.activation_rc;
}
static pw_buffer* pw_stream_dequeue_buffer(pw_stream* stream) {
    auto& s = *stream->scenario;
    return s.queue_cursor < s.queue_length ? s.queue[s.queue_cursor++] : nullptr;
}
static int pw_stream_queue_buffer(pw_stream* stream, pw_buffer*) {
    auto& s = *stream->scenario;
    ++s.observed.return_calls;
    if (s.input.requeue_rc < 0) ++s.observed.return_errors;
    return s.input.requeue_rc;
}
struct LoopLocker { explicit LoopLocker(pw_thread_loop*) {} void unlock() {} };

#define DECLARE_BACKEND(ns, ImageType, CAPTURE) \
namespace ns { \
struct PipeWireScreencap { \
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; \
    pw_stream stream; pw_stream* pw_stream_ = &stream; \
    bool connected_ = true, frame_wanted_ = false; \
    int frame_timeout_count_ = 0, frame_width_ = 1, frame_height_ = 1; \
    spa_video_format frame_format_ = Bgr; ImageType latest_frame_; \
    bool init() { ++loop.scenario->observed.inits; return connected_ = loop.scenario->input.init_success; } \
    bool wait_for_frame_locked(int); \
    bool copy_raw_frame(const spa_buffer*); \
    static void pw_on_core_error(void*, uint32_t, int, int, const char*); \
    static void pw_on_stream_state_changed(void*, pw_stream_state, pw_stream_state, const char*); \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); \
    static void pw_on_stream_process(void*); \
    void inactive(); \
    CAPTURE; \
}; \
}
DECLARE_BACKEND(upstream_probe, cv::Mat, bool screencap(cv::Mat&))
DECLARE_BACKEND(local_probe, Image, std::optional<Image> capture_image())
#include "pipewire_wait_extracted.inc"
#include "pipewire_frame_wait_extracted.inc"
#include "pipewire_reconnect_extracted.inc"
#include "pipewire_inactive_extracted.inc"
#include "pipewire_disconnect_extracted.inc"
#include "pipewire_format_extracted.inc"
#include "pipewire_process_extracted.inc"
#include "pipewire_copy_extracted.inc"

static std::optional<Image> capture(upstream_probe::PipeWireScreencap& backend) {
    cv::Mat frame;
    if (!backend.screencap(frame)) return {};
    return std::move(frame.image);
}
static std::optional<Image> capture(local_probe::PipeWireScreencap& backend) { return backend.capture_image(); }

template<class Backend> static void dispatch(void* opaque, Scenario& s, Event ev) {
    auto& b = *static_cast<Backend*>(opaque);
    const auto frame = [&](bool bad_tail) {
        s.supply(bad_tail);
        Backend::pw_on_stream_process(&b);
    };
    const auto drop = [&] { Backend::pw_on_core_error(&b, PW_ID_CORE, 0, -EPIPE, "test disconnect"); };
    const spa_pod rgb {1, 1, Rgb}, unsupported {1, 1, Unsupported};
    switch (ev) {
    case Frame: frame(false); break;
    case BadTail: frame(true); break;
    case NoFormat: Backend::pw_on_stream_param_changed(&b, SPA_PARAM_Format, nullptr); break;
    case RgbFormat: Backend::pw_on_stream_param_changed(&b, SPA_PARAM_Format, &rgb); break;
    case BadFormat: Backend::pw_on_stream_param_changed(&b, SPA_PARAM_Format, &unsupported); break;
    case Drop: drop(); break;
    case DropThenFrame: drop(); frame(false); break;
    case FrameThenDrop: frame(false); drop(); break;
    default: throw std::logic_error("unexpected callback event");
    }
}

template<class Backend> static std::vector<Observation> run(const Input& input, int captures, bool disconnected, bool seed,
                                                           size_t expected_events) {
    Scenario scenario(input);
    Backend b;
    b.loop = {&scenario, &dispatch<Backend>, &b};
    b.stream.scenario = &scenario;
    b.connected_ = !disconnected;
    const std::array<uint8_t, 3> old {17, 34, 51};
    if (seed) {
        scenario.bytes = old;
        if (!b.copy_raw_frame(&scenario.spa)) throw std::logic_error("test seed rejected");
        scenario.bytes = {9, 27, 81};
    }
    if (input.pause) b.inactive();
    std::vector<Observation> results;
    for (int i = 0; i < captures; ++i) {
        const auto frame = capture(b);
        auto snapshot = scenario.observed;
        snapshot.delivered = bool(frame);
        if (frame) {
            if (frame->empty() || frame->cols != 1 || frame->rows != 1 || frame->channels() != 3)
                throw std::logic_error("unexpected output layout");
            std::copy_n(frame->data, 3, snapshot.pixel.begin());
        }
        snapshot.connected = b.connected_;
        snapshot.wanted = b.frame_wanted_;
        snapshot.timeout_streak = b.frame_timeout_count_;
        results.push_back(snapshot);
    }
    if (scenario.cursor != expected_events) throw std::logic_error("unexpected number of scripted events consumed");
    return results;
}

using Pixel = std::array<uint8_t, 3>;
struct Expected {
    bool delivered;
    Pixel pixel;
    bool connected;
    int streak, signals, waits, returns, return_errors, inits, activations, deactivations = 0;
};
static Observation expected(Expected e) {
    return {e.delivered, e.pixel, e.connected, false, e.streak, e.signals, e.waits,
        e.returns, e.return_errors, e.inits, e.activations, e.deactivations};
}
static void print(const char* side, const Observation& o) {
    std::printf(" %s: ok=%d pixel=%u,%u,%u connected=%d wanted=%d streak=%d signals=%d waits=%d returns=%d return_errors=%d inits=%d activations=%d deactivations=%d\n",
        side, o.delivered, unsigned(o.pixel[0]), unsigned(o.pixel[1]), unsigned(o.pixel[2]), o.connected, o.wanted,
        o.timeout_streak, o.signals, o.waits, o.return_calls, o.return_errors, o.inits, o.activations, o.deactivations);
}

enum Verdict { Control, SharedGap, Difference };
static bool compare(const Input& input, Verdict verdict, const std::vector<Observation>& up_expected,
                    const std::vector<Observation>& local_expected, bool disconnected = false, bool seed = true) {
    const int count = static_cast<int>(up_expected.size());
    std::vector<Observation> upper, local;
    try {
        upper = run<upstream_probe::PipeWireScreencap>(input, count, disconnected, seed, disconnected ? 0 : input.events.size());
        local = run<local_probe::PipeWireScreencap>(input, count, disconnected, seed, input.events.size());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%.*s: %s\n", static_cast<int>(input.name.size()), input.name.data(), e.what());
        return false;
    }
    const bool same = upper == local;
    const bool matches = upper == up_expected && local == local_expected && same == (verdict != Difference);
    std::printf("%.*s: %s (%s)\n", static_cast<int>(input.name.size()), input.name.data(),
        verdict == Control ? "control" : verdict == SharedGap ? "shared-gap" : "difference", matches ? "as recorded" : "unexpected");
    for (int i = 0; i < count; ++i) { print("upstream", upper[i]); print("local", local[i]); }
    return matches;
}
static bool both(const Input& input, Verdict verdict, const std::vector<Observation>& output, bool seed = true) {
    return compare(input, verdict, output, output, false, seed);
}

int main() {
    const Pixel old {17, 34, 51}, fresh {9, 27, 81}, swapped {51, 34, 17}, fresh_rgb {81, 27, 9};
    bool ok = true;
    ok &= both({"valid-bgr", {Frame}}, Control, {expected({true, fresh, true, 0, 1, 1, 1, 0, 0, 1})});
    ok &= both({"valid-rgb-after-renegotiation", {RgbFormat, Frame}}, Control, {expected({true, fresh_rgb, true, 0, 2, 2, 1, 0, 0, 1})});
    ok &= both({"timeout-no-cache", {Timeout}}, Control, {expected({false, {}, true, 1, 0, 1, 0, 0, 0, 1})}, false);
    ok &= both({"timeout-replay-limit", {Timeout, Timeout, Timeout, Timeout, Frame}}, Control, {
        expected({true, old, true, 1, 0, 1, 0, 0, 0, 1}), expected({true, old, true, 2, 0, 2, 0, 0, 0, 2}),
        expected({true, old, true, 3, 0, 3, 0, 0, 0, 3}), expected({false, {}, true, 4, 0, 4, 0, 0, 0, 4}),
        expected({true, fresh, true, 0, 1, 5, 1, 0, 0, 5})});
    ok &= both({"wait-error-replays", {WaitError}}, SharedGap, {expected({true, old, true, 1, 0, 1, 0, 0, 0, 1})});
    ok &= both({"format-withdrawn-replays", {NoFormat, Timeout}}, SharedGap, {expected({true, old, true, 1, 0, 2, 0, 0, 0, 1})});
    ok &= both({"rgb-renegotiation-reinterprets-old-bgr", {RgbFormat, Timeout}}, SharedGap, {expected({true, swapped, true, 1, 1, 2, 0, 0, 0, 1})});
    ok &= both({"unsupported-format-replays-old", {BadFormat, Timeout}}, SharedGap, {expected({true, old, true, 1, 0, 2, 0, 0, 0, 1})});
    ok &= both({"tail-without-data-discards-valid-frame", {BadTail, Timeout}}, SharedGap, {expected({true, old, true, 1, 0, 2, 2, 0, 0, 1})});
    ok &= both({"queue-return-error-still-delivers", {Frame}, 0, -EINVAL}, SharedGap, {expected({true, fresh, true, 0, 1, 1, 1, 1, 0, 1})});
    ok &= both({"resume-failure-replays", {Timeout}, -EIO, 0, true}, SharedGap, {expected({true, old, true, 1, 0, 1, 0, 0, 0, 1, 1})});
    ok &= both({"disconnect-without-frame-needs-timeout", {Drop, Timeout}}, SharedGap,
        {expected({false, {}, false, 0, 0, 2, 0, 0, 0, 1})});
    ok &= both({"disconnect-then-frame-delivers", {DropThenFrame}}, SharedGap, {expected({true, fresh, false, 0, 1, 1, 1, 0, 0, 1})});
    ok &= both({"frame-then-disconnect-delivers", {FrameThenDrop}}, SharedGap, {expected({true, fresh, false, 0, 1, 1, 1, 0, 0, 1})});
    const auto upstream_disconnected = expected({false, {}, false, 0, 0, 0, 0, 0, 0, 0});
    ok &= compare({"disconnected-at-entry-init-fails", {}}, Difference,
        {upstream_disconnected}, {expected({false, {}, false, 0, 0, 0, 0, 0, 1, 0})}, true);
    ok &= compare({"disconnected-at-entry-init-recovers", {Frame}, 0, 0, false, true}, Difference,
        {upstream_disconnected}, {expected({true, fresh, true, 0, 1, 1, 1, 0, 1, 1})}, true);
    return ok ? 0 : 1;
}
