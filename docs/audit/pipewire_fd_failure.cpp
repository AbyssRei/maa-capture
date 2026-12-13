#include "MaaUtils/Logger.h"
#include <cstdint>
#include <cstdio>
#include <utility>

// Model ownership at the PipeWire boundary. No actual FD or socket is used.
struct pw_thread_loop {};
struct pw_loop {};
struct pw_context {};
struct pw_core {};
struct spa_hook {};
struct pw_core_events { int version; void (*error)(void*, uint32_t, int, int, const char*); };
constexpr int PW_VERSION_CORE_EVENTS = 1;
constexpr int MAA_WS_INVALID_STATE = 1, MAA_WS_STAGE_CONNECT = 2;
static pw_thread_loop loop;
static pw_loop raw_loop;
static pw_context context;
static pw_core core;
static int fd_calls = 0, daemon_calls = 0, last_fd = -1;
static bool fd_live = true, connect_succeeds = false;
static pw_thread_loop* pw_thread_loop_new(const char*, void*) { return &loop; }
static pw_loop* pw_thread_loop_get_loop(pw_thread_loop*) { return &raw_loop; }
static pw_context* pw_context_new(pw_loop*, void*, int) { return &context; }
static pw_core* pw_context_connect_fd(pw_context*, int fd, void*, int) {
    ++fd_calls; last_fd = fd;
    if (!fd_live) return nullptr;
    if (!connect_succeeds) { fd_live = false; return nullptr; }
    return &core;
}
static pw_core* pw_context_connect(pw_context*, void*, int) { ++daemon_calls; return &core; }
static void pw_core_add_listener(pw_core*, spa_hook*, const pw_core_events*, void*) {}
static int capture_error(int value, int, const char*, uint64_t) { return value; }
struct FakeBase {
    int pipewire_fd_ = 42, error_ = 0;
    uint64_t method_ = 1;
    bool portal_source_ = true, portal_consumed_ = false;
    pw_thread_loop* pw_thread_loop_ = nullptr;
    pw_context* pw_context_ = nullptr;
    pw_core* pw_core_ = nullptr;
    spa_hook core_hook_;
    void close_internal() { pw_thread_loop_ = nullptr; pw_context_ = nullptr; pw_core_ = nullptr; }
    static void pw_on_core_error(void*, uint32_t, int, int, const char*) {}
};
namespace upstream_probe { struct PipeWireScreencap : FakeBase { bool pw_init(); }; }
namespace local_probe { struct PipeWireScreencap : FakeBase { bool pw_init(); }; }
#include "pipewire_fd_extracted.inc"

int main() {
    upstream_probe::PipeWireScreencap upstream;
    fd_calls = daemon_calls = 0; fd_live = true; connect_succeeds = false;
    if (upstream.pw_init() || fd_calls != 1 || fd_live || upstream.pipewire_fd_ != 42) return 1;
    // The test explicitly models another owner subsequently reusing number 42.
    fd_live = true;
    if (upstream.pw_init() || fd_calls != 2 || last_fd != 42 || fd_live || daemon_calls) return 2;

    local_probe::PipeWireScreencap local;
    fd_calls = daemon_calls = 0; fd_live = true; connect_succeeds = false;
    if (local.pw_init() || fd_calls != 1 || fd_live || local.pipewire_fd_ != -1 || !local.portal_consumed_) return 3;
    fd_live = true;
    if (local.pw_init() || fd_calls != 1 || !fd_live || daemon_calls || local.error_ != MAA_WS_INVALID_STATE) return 4;

    upstream_probe::PipeWireScreencap upstream_a, upstream_b;
    fd_calls = daemon_calls = 0; fd_live = true; connect_succeeds = true;
    if (!upstream_a.pw_init() || fd_calls != 1 || upstream_a.pipewire_fd_ != -1) return 5;
    connect_succeeds = false;
    if (upstream_b.pw_init() || fd_calls != 2 || last_fd != 42 || fd_live || !upstream_a.pw_core_) return 6;

    local_probe::PipeWireScreencap local_a, local_b;
    fd_calls = daemon_calls = 0; fd_live = true; connect_succeeds = true;
    if (!local_a.pw_init() || fd_calls != 1 || local_a.pipewire_fd_ != -1) return 7;
    connect_succeeds = false;
    if (local_b.pw_init() || fd_calls != 2 || last_fd != 42 || fd_live || !local_a.pw_core_) return 8;
    std::puts("Failed connect: upstream retries retained fd number; local rejects consumed descriptor without another connect");
    std::puts("Two instances given same number: both implementations call connect twice; injected second failure closes fake fd while first core remains");
}
