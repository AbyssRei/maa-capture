// Actual headers establish type traits; extracted destructors use fake calls.
// This is a Windows-hosted control-flow test, not a Linux memfd experiment.
#include <type_traits>
#include <cstdio>
#include "MaaUtils/Logger.h"
#include "MemfdBuffer.h"
#define __linux__ 1
#include "maa-capture/Linux/MemfdBuffer.h"
#undef __linux__

static_assert(std::is_copy_constructible_v<upstream_audit::MemfdBuffer>);
static_assert(std::is_copy_assignable_v<upstream_audit::MemfdBuffer>);
static_assert(!std::is_copy_constructible_v<mws::MemfdBuffer>);
static_assert(!std::is_copy_assignable_v<mws::MemfdBuffer>);

static int closes, unmaps, last_fd;
static int fake_close(int fd) { ++closes; last_fd = fd; return 0; }
static int fake_munmap(void*, int) { ++unmaps; return 0; }
#define close fake_close
#define munmap fake_munmap
#define DECLARE_PROBE(ns) namespace ns { struct MemfdProbe { \
    explicit MemfdProbe(int fd) : fd_(fd), ptr_(fd >= 0 ? reinterpret_cast<void*>(1) : nullptr) {} ~MemfdProbe(); \
    int fd_, size_ = 4; void* ptr_; \
}; }
DECLARE_PROBE(upper_probe)
DECLARE_PROBE(local_probe)
#include "memfd_destructor_extracted.inc"

template<class Probe> bool run(int fd, int expected_closes, int expected_unmaps) {
    closes = unmaps = 0; last_fd = -99;
    { Probe buffer(fd); }
    if (closes != expected_closes || unmaps != expected_unmaps) return false;
    return !closes || last_fd == fd;
}
int main() {
    if (!run<upper_probe::MemfdProbe>(0, 0, 0) || !run<local_probe::MemfdProbe>(0, 1, 1)) return 1;
    if (!run<upper_probe::MemfdProbe>(-1, 1, 0) || !run<local_probe::MemfdProbe>(-1, 0, 0)) return 2;
    if (!run<upper_probe::MemfdProbe>(5, 1, 1) || !run<local_probe::MemfdProbe>(5, 1, 1)) return 3;
    closes = unmaps = 0;
    { upper_probe::MemfdProbe first(5); auto copy = first; }
    if (closes != 2 || unmaps != 2) return 4;
    std::puts("Upstream permits copying; local rejects copying. Fake destructor: fd 0 upper skips cleanup; fd -1 upper calls close, local skips; fd 5 both clean. Simulated upper copy cleans twice.");
}
