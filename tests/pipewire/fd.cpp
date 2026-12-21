// Only this Linux test executable replaces the native FD handoff. The normal
// protocol runner still uses libpipewire and real connected sockets.
#include "maa-capture/Linux/PipeWireScreencap.h"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <pipewire/core.h>
#include <pipewire/thread-loop.h>
#include <dlfcn.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

static int global_refs;
extern "C" void pw_init(int* argc, char** argv[]) {
    static auto real = reinterpret_cast<decltype(&pw_init)>(dlsym(RTLD_NEXT, "pw_init"));
    real(argc, argv);
    ++global_refs;
}
extern "C" void pw_deinit() {
    static auto real = reinterpret_cast<decltype(&pw_deinit)>(dlsym(RTLD_NEXT, "pw_deinit"));
    --global_refs;
    real();
}

namespace {
int sockets[2], calls = 0, recycled = -1;
struct stat original {}, replacement {};

bool matches(int fd, const struct stat& expected) {
    struct stat actual {};
    return fstat(fd, &actual) == 0 && actual.st_dev == expected.st_dev && actual.st_ino == expected.st_ino;
}

void test_direct(bool inactive) {
    // Reserve the next available number, then let the backend duplicate into it.
    int slot = fcntl(sockets[0], F_DUPFD_CLOEXEC, 3);
    CHECK(slot >= 0 && close(slot) == 0);
    {
        mws::PipeWireScreencap unit(mws::CaptureTarget::pipewire(sockets[0], 41));
        CHECK(matches(slot, original));
        if (inactive) unit.inactive();
        else unit.close();
        CHECK(fcntl(slot, F_GETFD) == -1 && errno == EBADF);
        CHECK(dup2(sockets[1], slot) == slot);
        unit.inactive();
        unit.close();
        CHECK(!unit.init() && unit.last_error().code == MAA_WS_INVALID_STATE);
        CHECK(calls == 0);
    }
    CHECK(matches(slot, replacement));
    close(slot);
}

enum class Fault { None, Loop, Context, Start };
pw_thread_loop* capture_loop = nullptr;
Fault fault = Fault::None;
int attempts = 0;

void test_initialization(Fault failure, bool through_manager) {
    fault = failure;
    const int slot = fcntl(sockets[0], F_DUPFD_CLOEXEC, 3);
    CHECK(slot >= 0 && close(slot) == 0);
    const auto target = mws::CaptureTarget::pipewire(sockets[0], 41);
    const auto verify = [&](const MaaWSError& error) {
        std::printf("code=%u stage=%u native=%lld attempts=%d\n", error.code, error.stage,
                    static_cast<long long>(error.native_code), attempts);
        CHECK(fcntl(slot, F_GETFD) == -1 && errno == EBADF);
        CHECK(dup2(sockets[1], slot) == slot);
        CHECK(error.code == MAA_WS_CAPTURE_FAILED && error.stage == MAA_WS_STAGE_CONNECT);
        CHECK(error.method == MAA_WS_METHOD_PIPEWIRE && !std::strcmp(error.native_domain, "errno"));
        CHECK(error.native_code == (failure == Fault::Loop ? EMFILE : failure == Fault::Context ? ENOMEM : EAGAIN));
    };
    if (through_manager) {
        MaaWSCaptureOptions options {};
        options.struct_size = sizeof(options);
        options.target = target;
        options.methods = MAA_WS_METHOD_PIPEWIRE;
        MaaWSError error {};
        error.struct_size = sizeof(error);
        auto manager = MaaWSManagerCreate(&options, &error);
        CHECK(manager && matches(slot, original));
        CHECK(!MaaWSManagerConnect(manager) && MaaWSManagerGetLastError(manager, &error));
        verify(error);
        CHECK(!MaaWSManagerConnect(manager) && MaaWSManagerGetLastError(manager, &error));
        CHECK(error.code == MAA_WS_INVALID_STATE);
        MaaWSManagerInactive(manager);
        MaaWSManagerDestroy(manager);
    } else {
        mws::PipeWireScreencap unit(target);
        CHECK(matches(slot, original) && !unit.init());
        verify(unit.last_error());
        CHECK(!unit.init() && unit.last_error().code == MAA_WS_INVALID_STATE);
        unit.inactive();
        unit.close();
    }
    CHECK(attempts == 1 && calls == (failure == Fault::Start ? 1 : 0) && matches(slot, replacement));
    close(slot);
}

void test_handoff(bool check_error) {
    MaaWSCaptureOptions options {};
    options.struct_size = sizeof(options);
    options.target = mws::CaptureTarget::pipewire(sockets[0], 41);
    options.methods = MAA_WS_METHOD_PIPEWIRE;
    MaaWSError error {};
    error.struct_size = sizeof(error);
    auto manager = MaaWSManagerCreate(&options, &error);
    CHECK(manager);
    CHECK(!MaaWSManagerConnect(manager));
    CHECK(MaaWSManagerGetLastError(manager, &error));
    const auto first = error;
    CHECK(!MaaWSManagerConnect(manager));
    CHECK(MaaWSManagerGetLastError(manager, &error) && error.code == MAA_WS_INVALID_STATE);
    MaaWSManagerInactive(manager);
    MaaWSManagerDestroy(manager);
    CHECK(calls == 1 && recycled >= 0 && matches(recycled, replacement));
    close(recycled);
    CHECK(first.code == MAA_WS_CAPTURE_FAILED);
    if (check_error) {
        std::printf("stage=%u method=%llu native=%lld domain=%s\n", first.stage,
                    static_cast<unsigned long long>(first.method), static_cast<long long>(first.native_code), first.native_domain);
        CHECK(first.stage == MAA_WS_STAGE_CONNECT && first.method == MAA_WS_METHOD_PIPEWIRE);
        CHECK(first.native_code == ECONNREFUSED && !std::strcmp(first.native_domain, "errno"));
    }
}
} // namespace

// Forward all non-injected calls to libpipewire, including real loop creation
// when testing context failure. Each CTest case runs in a separate process.
extern "C" pw_thread_loop* pw_thread_loop_new(const char* name, const spa_dict* props) {
    if (fault == Fault::Loop) {
        ++attempts;
        errno = EMFILE;
        return nullptr;
    }
    auto next = reinterpret_cast<decltype(&pw_thread_loop_new)>(dlsym(RTLD_NEXT, "pw_thread_loop_new"));
    auto* loop = next ? next(name, props) : nullptr;
    if (name && !std::strcmp(name, "maa-capture")) capture_loop = loop;
    return loop;
}

extern "C" int pw_thread_loop_start(pw_thread_loop* loop) {
    if (fault == Fault::Start && loop == capture_loop) {
        ++attempts;
        errno = EINVAL; // return value, not stale errno, is authoritative
        return -EAGAIN;
    }
    auto next = reinterpret_cast<decltype(&pw_thread_loop_start)>(dlsym(RTLD_NEXT, "pw_thread_loop_start"));
    return next ? next(loop) : -ENOSYS;
}

extern "C" pw_context* pw_context_new(pw_loop* loop, pw_properties* props, size_t size) {
    if (fault == Fault::Context) {
        ++attempts;
        errno = ENOMEM;
        return nullptr;
    }
    auto next = reinterpret_cast<decltype(&pw_context_new)>(dlsym(RTLD_NEXT, "pw_context_new"));
    return next ? next(loop, props, size) : nullptr;
}

extern "C" pw_core* pw_context_connect_fd(pw_context* context, int fd, pw_properties* props, size_t size) {
    ++calls;
    if (fault == Fault::Start) {
        auto next = reinterpret_cast<decltype(&pw_context_connect_fd)>(dlsym(RTLD_NEXT, "pw_context_connect_fd"));
        if (next) return next(context, fd, props, size);
    }
    // PipeWire consumes the duplicate on error. Immediately recycle its number
    // for the other socket endpoint to detect a second close during rollback.
    if (fd != sockets[0] && matches(fd, original) && close(fd) == 0)
        recycled = dup2(sockets[1], fd);
    errno = ECONNREFUSED;
    return nullptr;
}

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2 && socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0);
        CHECK(fstat(sockets[0], &original) == 0 && fstat(sockets[1], &replacement) == 0);
        // Reject the unsupported policy before duplicating a caller grant.
        CHECK(MaaWSGetAbiVersion() == 4);
        CHECK(!(MaaWSGetApiFeatures() & MAA_WS_FEATURE_NATIVE_SAMPLE_AGE));
        MaaWSCaptureOptions strict {sizeof(strict)};
        strict.target = mws::CaptureTarget::pipewire(sockets[0], 1);
        strict.policy.max_native_sample_age_ns = 1;
        MaaWSError unsupported {sizeof(unsupported)};
        CHECK(!MaaWSManagerCreate(&strict, &unsupported));
        CHECK(unsupported.code == MAA_WS_UNSUPPORTED_OPTION && unsupported.stage == MAA_WS_STAGE_CREATE);
        CHECK(global_refs == 0 && calls == 0 && matches(sockets[0], original));
        if (!std::strcmp(argv[1], "inactive")) test_direct(true);
        else if (!std::strcmp(argv[1], "close")) test_direct(false);
        else if (!std::strcmp(argv[1], "reuse")) test_handoff(false);
        else if (!std::strcmp(argv[1], "error")) test_handoff(true);
        else if (!std::strcmp(argv[1], "loop_failure")) test_initialization(Fault::Loop, false);
        else if (!std::strcmp(argv[1], "context_failure")) test_initialization(Fault::Context, false);
        else if (!std::strcmp(argv[1], "start_failure")) test_initialization(Fault::Start, true);
        else if (!std::strcmp(argv[1], "manager_loop_failure")) test_initialization(Fault::Loop, true);
        else if (!std::strcmp(argv[1], "manager_context_failure")) test_initialization(Fault::Context, true);
        else return 2;
        CHECK(matches(sockets[0], original) && matches(sockets[1], replacement));
        if (global_refs) std::fprintf(stderr, "unbalanced PipeWire init references: %d\n", global_refs);
        CHECK(global_refs == 0);
        close(sockets[0]);
        close(sockets[1]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FD check failed: %s\n", e.what());
        return 1;
    }
}
