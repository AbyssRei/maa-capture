// Exact constructors with fake allocation; no actual Linux/Wayland calls.
#include <cstdio>
#include <cstdlib>
struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogError Log()
#define VAR(x) (x)
#define DECLARE_PROBE(ns) namespace ns { struct MemfdProbe { \
    MemfdProbe(int, int, int); bool create_buffer() { return true; } \
    int size_; bool available_ = false; \
}; }
DECLARE_PROBE(upper_probe)
DECLARE_PROBE(local_probe)
#include "memfd_size_extracted.inc"

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    const int which = std::atoi(argv[1]);
    const int height = std::atoi(argv[2]);
    const int stride = std::atoi(argv[3]);
    if (which == 0) {
        upper_probe::MemfdProbe p(1, height, stride);
        std::printf("upstream size=%d available=%d\n", p.size_, p.available_);
    } else {
        local_probe::MemfdProbe p(1, height, stride);
        std::printf("local size=%d available=%d\n", p.size_, p.available_);
    }
}
