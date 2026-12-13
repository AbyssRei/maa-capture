// Fixed source methods executed with controlled PipeWire and image substitutes.
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return false; } } while (0)
struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogInfo Log()
#define LogWarn Log()
#define LogError Log()
#define VAR(x) (x)

struct Image { int pixel = 0; };
namespace cv { using Mat = Image; }
enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr };
enum pw_stream_state { PW_STREAM_STATE_STREAMING, PW_STREAM_STATE_ERROR, PW_STREAM_STATE_UNCONNECTED };
struct spa_pod { unsigned width = 1, height = 1; spa_video_format format = fake_bgr; };
struct spa_buffer { unsigned n_datas = 1; int pixel = 1; };
struct pw_buffer { spa_buffer* buffer; };
struct spa_hook { bool attached = false; };
#define spa_zero(x) (x) = {}
struct pw_core_events {
    unsigned version;
    void (*error)(void*, uint32_t, int, int, const char*);
};
struct pw_stream_events {
    unsigned version;
    void (*state_changed)(void*, pw_stream_state, pw_stream_state, const char*);
    void (*param_changed)(void*, uint32_t, const spa_pod*);
    void (*process)(void*);
};
struct pw_thread_loop {};
struct pw_loop {};
struct pw_context {};
struct pw_core {};
struct pw_properties {};
struct pw_stream {};
enum pw_stream_flags { PW_STREAM_FLAG_AUTOCONNECT = 1, PW_STREAM_FLAG_DONT_RECONNECT = 2, PW_STREAM_FLAG_MAP_BUFFERS = 4 };
constexpr unsigned PW_ID_CORE = 0, SPA_PARAM_Format = 1, PW_VERSION_CORE_EVENTS = 0, PW_VERSION_STREAM_EVENTS = 0;
constexpr unsigned PW_DIRECTION_INPUT = 1, SPA_DATA_MemFd = 1, SPA_DATA_DmaBuf = 2;
constexpr unsigned SPA_TYPE_OBJECT_ParamBuffers = 3, SPA_PARAM_Buffers = 4, SPA_PARAM_BUFFERS_dataType = 5;
constexpr auto PW_KEY_MEDIA_TYPE = "media.type", PW_KEY_MEDIA_CATEGORY = "media.category", PW_KEY_MEDIA_ROLE = "media.role";
constexpr int MAA_WS_INVALID_STATE = 2, MAA_WS_STAGE_CONNECT = 3;
static int capture_error(int code, int, const char*, uint64_t) { return code; }
struct spa_pod_builder {};
#define SPA_POD_BUILDER_INIT(ptr, size) spa_pod_builder{}
#define SPA_POD_CHOICE_FLAGS_Int(value) (value)
static const spa_pod* make_video_format_pod(spa_pod_builder&, bool) { static spa_pod pod; return &pod; }
static const spa_pod* spa_pod_builder_add_object(spa_pod_builder*, ...) { static spa_pod pod; return &pod; }
static void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) { w = p->width; h = p->height; f = p->format; }
struct SpaFormatInfo {};
static const SpaFormatInfo* spa_format_info(spa_video_format f) { static SpaFormatInfo info; return f == fake_bgr ? &info : nullptr; }

enum Failure { None, Loop, Context, CoreBeforeTransfer, CoreAfterTransfer, CoreListener, Stream, Start, Connect, Negotiate };
struct Probe {
    Failure fail = None;
    pw_thread_loop thread_loop;
    pw_loop loop;
    pw_context ctx;
    pw_core core;
    pw_properties props;
    pw_stream stream;
    bool loop_live = false, context_live = false, core_live = false, stream_live = false;
    bool fd_open = true, fd_adopted = false, success_on_reused_fd = false;
    int fd_calls = 0, daemon_calls = 0, signals = 0, copies = 0, dequeues = 0, connects = 0;
    int return_failure_at = 0, failed_returns = 0;
    std::vector<pw_buffer*> available, returned;
    bool replenish = false;
    unsigned replenish_limit = 0;
    int stopped_unstarted = 0;
    bool running = false;
    std::string destruction;
    std::function<void()> event;
};
static Probe probe;

static pw_thread_loop* pw_thread_loop_new(const char*, void*) {
    if (probe.fail == Loop) return nullptr;
    probe.loop_live = true;
    return &probe.thread_loop;
}
static pw_loop* pw_thread_loop_get_loop(pw_thread_loop*) { return &probe.loop; }
static pw_context* pw_context_new(pw_loop*, void*, unsigned) {
    if (probe.fail == Context) return nullptr;
    probe.context_live = true;
    return &probe.ctx;
}
static pw_core* pw_context_connect_fd(pw_context*, int, void*, unsigned) {
    ++probe.fd_calls;
    if (probe.fail == CoreBeforeTransfer) return nullptr;
    if (probe.fail == CoreAfterTransfer) { probe.fd_open = false; return nullptr; }
    if (!probe.fd_open && !probe.success_on_reused_fd) return nullptr;
    probe.fd_adopted = probe.core_live = true;
    return &probe.core;
}
static pw_core* pw_context_connect(pw_context*, void*, unsigned) {
    ++probe.daemon_calls;
    probe.core_live = true;
    return &probe.core;
}
static int pw_core_add_listener(pw_core*, spa_hook* h, const pw_core_events*, void*) {
    if (probe.fail == CoreListener) return -ENOTSUP;
    h->attached = true;
    return 0;
}
static pw_properties* pw_properties_new(const char*, ...) { return &probe.props; }
static pw_stream* pw_stream_new(pw_core*, const char*, pw_properties*) {
    if (probe.fail == Stream) return nullptr;
    probe.stream_live = true;
    return &probe.stream;
}
static void pw_stream_add_listener(pw_stream*, spa_hook* h, const pw_stream_events*, void*) { h->attached = true; }
static int pw_thread_loop_start(pw_thread_loop*) {
    if (probe.fail == Start) return -EIO;
    probe.running = true;
    return 0;
}
static int pw_stream_connect(pw_stream*, unsigned, uint32_t, pw_stream_flags, const spa_pod**, unsigned) {
    ++probe.connects;
    return probe.fail == Connect ? -EIO : 0;
}
static void pw_thread_loop_stop(pw_thread_loop*) {
    if (!probe.running) ++probe.stopped_unstarted;
    probe.running = false;
}
static void spa_hook_remove(spa_hook* h) { h->attached = false; }
static void pw_stream_destroy(pw_stream*) { probe.stream_live = false; probe.destruction += 'S'; }
static void pw_core_disconnect(pw_core*) {
    probe.core_live = false;
    if (probe.fd_adopted) probe.fd_open = probe.fd_adopted = false;
    probe.destruction += 'C';
}
static void pw_context_destroy(pw_context*) { probe.context_live = false; probe.destruction += 'X'; }
static void pw_thread_loop_destroy(pw_thread_loop*) { probe.loop_live = false; probe.destruction += 'L'; }
static void pw_thread_loop_signal(pw_thread_loop*, bool) { ++probe.signals; }
struct LoopLocker { explicit LoopLocker(pw_thread_loop*) {} };
template<class Pred> static bool loop_wait_until(pw_thread_loop*, int, Pred pred) {
    if (probe.fail == Negotiate) return false;
    if (probe.event) probe.event();
    return pred();
}
static pw_buffer* pw_stream_dequeue_buffer(pw_stream*) {
    ++probe.dequeues;
    if (probe.available.empty()) return nullptr;
    auto* b = probe.available.front();
    probe.available.erase(probe.available.begin());
    return b;
}
static int pw_stream_queue_buffer(pw_stream*, pw_buffer* b) {
    probe.returned.push_back(b);
    if (probe.return_failure_at == static_cast<int>(probe.returned.size())) {
        ++probe.failed_returns;
        return -EPIPE;
    }
    if (probe.replenish && probe.returned.size() < probe.replenish_limit) probe.available.push_back(b);
    return 0;
}

#define DECLARE_PROBE(ns, ImageType) \
namespace ns { \
struct PipeWireScreencap { \
    pw_thread_loop* pw_thread_loop_ = nullptr; \
    pw_context* pw_context_ = nullptr; \
    pw_core* pw_core_ = nullptr; \
    pw_stream* pw_stream_ = nullptr; \
    spa_hook stream_hook_, core_hook_; \
    bool connected_ = false, frame_wanted_ = false; \
    int pipewire_fd_ = 42, error_ = 0; \
    bool portal_source_ = true, portal_consumed_ = false; \
    uint64_t method_ = 64; \
    uint32_t pipewire_node_id_ = 7; \
    int frame_timeout_count_ = 0, frame_width_ = 0, frame_height_ = 0; \
    spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; \
    ImageType latest_frame_; \
    void close_internal(); \
    bool init(); \
    bool pw_init(); \
    bool pw_create_stream(); \
    bool pw_connect_stream(uint32_t); \
    static void pw_on_core_error(void*, uint32_t, int, int, const char*); \
    static void pw_on_stream_state_changed(void*, pw_stream_state, pw_stream_state, const char*); \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); \
    static void pw_on_stream_process(void*); \
    bool copy_raw_frame(const spa_buffer* b) { \
        if (frame_width_ <= 0 || frame_height_ <= 0) return false; \
        ++probe.copies; latest_frame_.pixel = b->pixel; return true; \
    } \
}; \
}
DECLARE_PROBE(upstream, cv::Mat)
DECLARE_PROBE(local, Image)
#include "pipewire_pending_extracted.inc"

template<class T> static void negotiate(T& subject) {
    probe.event = [&subject] {
        const spa_pod fmt;
        T::pw_on_stream_param_changed(&subject, SPA_PARAM_Format, &fmt);
    };
}

template<class T> static bool lifecycle(const char* name, bool local) {
    struct Case { Failure fail; const char* destruction; int fd_calls; bool still_open; };
    for (const Case c : {Case{Loop, "", 0, true}, {Context, "L", 0, true}, {CoreBeforeTransfer, "XL", 1, true},
                         {CoreAfterTransfer, "XL", 1, false}, {Stream, "CXL", 1, false},
                         {Start, "SCXL", 1, false}, {Connect, "SCXL", 1, false}, {Negotiate, "SCXL", 1, false}}) {
        probe = {};
        probe.fail = c.fail;
        T subject;
        negotiate(subject);
        CHECK(!subject.init() && !subject.connected_);
        CHECK(!probe.loop_live && !probe.context_live && !probe.core_live && !probe.stream_live && !probe.running);
        CHECK(probe.destruction == c.destruction && probe.fd_calls == c.fd_calls && probe.fd_open == c.still_open);
        CHECK((probe.stopped_unstarted > 0) == (c.fail != Loop && c.fail <= Start));
        subject.close_internal();
        CHECK(probe.destruction == c.destruction);
        if (c.fail == Loop || c.fail == Context || c.fail == CoreBeforeTransfer || c.fail == Stream) {
            probe.fail = None;
            const bool retry_ok = subject.init();
            const bool expect = !local || c.fail == Loop || c.fail == Context;
            CHECK(expect == retry_ok);
            if (c.fail == CoreBeforeTransfer) {
                CHECK(probe.fd_calls == (local ? 1 : 2) && probe.daemon_calls == 0);
                if (local) CHECK(probe.fd_open && subject.error_ == MAA_WS_INVALID_STATE);
            }
            if (c.fail == Stream) CHECK(probe.fd_calls == 1 && probe.daemon_calls == (local ? 0 : 1));
            subject.close_internal();
        }
    }
    probe = {};
    probe.fail = CoreListener;
    T subject;
    negotiate(subject);
    CHECK(subject.init() && subject.connected_ && probe.connects == 1 && !subject.core_hook_.attached);
    subject.close_internal();
    CHECK(probe.destruction == "SCXL");
    std::printf("%s lifecycle: 8 failure paths; no mock object left; early FD and retry cases verified; core listener error ignored\n", name);
    return true;
}

template<class T> static bool callbacks(const char* name) {
    probe = {};
    T subject;
    negotiate(subject);
    CHECK(subject.init());
    subject.latest_frame_.pixel = 31;
    subject.frame_wanted_ = true;
    T::pw_on_stream_param_changed(&subject, SPA_PARAM_Format, nullptr);
    CHECK(subject.frame_width_ == 1 && subject.frame_height_ == 1 && subject.frame_format_ == fake_bgr);
    CHECK(subject.latest_frame_.pixel == 31 && subject.frame_wanted_ && probe.signals == 1);

    spa_buffer valid {1, 41}, malformed {0, 51};
    pw_buffer a {&valid}, b {&malformed};
    probe.available = {&a, &b};
    T::pw_on_stream_process(&subject);
    CHECK(probe.returned == (std::vector<pw_buffer*>{&a, &b}) && probe.copies == 0 && subject.frame_wanted_);
    CHECK(probe.signals == 1 && subject.latest_frame_.pixel == 31);

    b.buffer = &valid;
    for (int fail_slot : {1, 2}) {
        subject.frame_wanted_ = true;
        probe.available = {&a, &b}; probe.returned.clear(); probe.return_failure_at = fail_slot;
        const auto signals = probe.signals;
        T::pw_on_stream_process(&subject);
        CHECK(!subject.frame_wanted_ && probe.signals == signals + 1 && probe.failed_returns == fail_slot);
        CHECK(probe.returned == (std::vector<pw_buffer*>{&a, &b}));
    }
    CHECK(probe.copies == 2 && subject.latest_frame_.pixel == 41);

    // The return stub schedules another item for a finite number of rounds.
    // Start with two buffers: one latest may be retained while the other recirculates.
    probe.available = {&a, &b}; probe.returned.clear(); probe.return_failure_at = 0;
    probe.replenish = true; probe.replenish_limit = 512; probe.dequeues = 0;
    CHECK(!subject.frame_wanted_);
    T::pw_on_stream_process(&subject);
    CHECK(probe.returned.size() == 513 && probe.dequeues == 514 && probe.copies == 2);
    subject.close_internal();
    std::printf("%s callbacks: null Format retains state; unusable final buffer hides valid earlier buffer; queue errors ignored; 513 returns during idle drain\n", name);
    return true;
}

int main() {
    return lifecycle<upstream::PipeWireScreencap>("upstream", false) && lifecycle<local::PipeWireScreencap>("local", true)
        && callbacks<upstream::PipeWireScreencap>("upstream") && callbacks<local::PipeWireScreencap>("local") ? 0 : 1;
}
