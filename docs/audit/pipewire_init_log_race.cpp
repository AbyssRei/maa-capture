// Exercise original init and format-callback methods with synchronized proxy
// fields. The proxies record the overlap without racing on real int objects.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <ostream>
#include <thread>

struct Observation {
    std::mutex mutex;
    std::condition_variable cv;
    bool writer_inside = false;
    bool log_read_during_write = false;
    bool timed_out = false;
};

struct Field {
    std::atomic<int> value {0};
    Observation* observation = nullptr;
    bool intercept_write = false;
    Field& operator=(int next) {
        if (intercept_write) {
            std::unique_lock lock(observation->mutex);
            observation->writer_inside = true;
            observation->cv.notify_all();
            if (!observation->cv.wait_for(lock, std::chrono::seconds(5), [&] { return observation->log_read_during_write; }))
                observation->timed_out = true;
        }
        value.store(next);
        return *this;
    }
    operator int() const {
        if (intercept_write) {
            std::lock_guard lock(observation->mutex);
            if (observation->writer_inside) {
                observation->log_read_during_write = true;
                observation->cv.notify_all();
            }
        }
        return value.load();
    }
};

struct AuditLog {
    template<class T> AuditLog& operator<<(const T&) { return *this; }
    AuditLog& operator<<(const Field& field) { (void)static_cast<int>(field); return *this; }
};
#define LogInfo AuditLog()
#define LogError AuditLog()
#define LogDebug AuditLog()
#define VAR(x) " " #x "=" << (x)

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr };
constexpr uint32_t SPA_PARAM_Format = 1;
struct spa_pod { uint32_t width, height; spa_video_format format; };
void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) {
    w = p->width; h = p->height; f = p->format;
}
struct SpaFormatInfo {};
const SpaFormatInfo* spa_format_info(spa_video_format f) {
    static SpaFormatInfo info;
    return f == fake_bgr ? &info : nullptr;
}
struct pw_thread_loop {
    std::mutex mutex;
    Observation* observation = nullptr;
    std::function<void()> event;
    std::thread thread;
};
void pw_thread_loop_signal(pw_thread_loop*, bool) {}
struct LoopLocker {
    pw_thread_loop* loop;
    explicit LoopLocker(pw_thread_loop* p) : loop(p) { loop->mutex.lock(); }
    ~LoopLocker() {
        loop->mutex.unlock();
        if (!loop->event) return;
        loop->thread = std::thread([p = loop] {
            std::lock_guard lock(p->mutex);
            p->event();
        });
        std::unique_lock lock(loop->observation->mutex);
        if (!loop->observation->cv.wait_for(lock, std::chrono::seconds(5), [&] { return loop->observation->writer_inside; }))
            loop->observation->timed_out = true;
    }
};
template<class Predicate> bool loop_wait_until(pw_thread_loop*, int, Predicate pred) { return pred(); }

#define DECLARE_PROBE(ns) \
namespace ns { \
struct PipeWireScreencap { \
    Observation observation; pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; \
    std::atomic<bool> connected_ {false}; Field frame_width_, frame_height_; \
    spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; uint32_t pipewire_node_id_ = 42; \
    PipeWireScreencap() { \
        loop.observation = &observation; frame_width_.observation = &observation; \
        frame_width_.value.store(640); frame_height_.value.store(480); \
    } \
    void close_internal() { connected_ = false; } \
    bool pw_init() { return true; } bool pw_create_stream() { return true; } \
    bool pw_connect_stream(uint32_t) { return true; } bool init(); \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); \
}; \
}
DECLARE_PROBE(upstream_probe)
DECLARE_PROBE(local_probe)
#include "pipewire_format_extracted.inc"
#include "pipewire_init_order_extracted.inc"

template<class T> bool probe(const char* name, bool inject_overlap) {
    T capture;
    spa_pod format {1920, 1080, fake_bgr};
    if (inject_overlap) {
        capture.frame_width_.intercept_write = true;
        capture.loop.event = [&] { T::pw_on_stream_param_changed(&capture, SPA_PARAM_Format, &format); };
    }
    const bool result = capture.init();
    if (capture.loop.thread.joinable()) capture.loop.thread.join();
    const auto& observed = capture.observation;
    std::printf("%s inject=%d init=%d writer_inside=%d read_overlap=%d timeout=%d final_width=%d\n", name,
        inject_overlap, result, observed.writer_inside, observed.log_read_during_write, observed.timed_out,
        static_cast<int>(capture.frame_width_));
    return result && observed.writer_inside == inject_overlap && observed.log_read_during_write == inject_overlap && !observed.timed_out;
}
int main() {
    return probe<upstream_probe::PipeWireScreencap>("upstream", false) &&
           probe<upstream_probe::PipeWireScreencap>("upstream", true) &&
           probe<local_probe::PipeWireScreencap>("local", false) &&
           probe<local_probe::PipeWireScreencap>("local", true) ? 0 : 1;
}
