// Both original mapping helpers; mmap/ioctl and PipeWire data are controlled substitutes.
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using __u64 = uint64_t;
struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogWarn Log()
#define LogError Log()
struct dma_buf_sync { __u64 flags; };
constexpr __u64 DMA_BUF_SYNC_READ = 1, DMA_BUF_SYNC_START = 2, DMA_BUF_SYNC_END = 4;
constexpr int DMA_BUF_IOCTL_SYNC = 9;
constexpr int SPA_DATA_MemFd = 1, SPA_DATA_DmaBuf = 2;
constexpr int PROT_READ = 1, MAP_PRIVATE = 2, MAP_SHARED = 3;
#define MAP_FAILED reinterpret_cast<void*>(-1)
struct spa_chunk { uint32_t size = 0; };
struct spa_data { void* data = nullptr; int type = 0, fd = -1; uint32_t maxsize = 0; spa_chunk* chunk = nullptr; };
static uint8_t mapped_data[32]{};
static int mmap_calls = 0, unmap_calls = 0;
static bool fail_start = false;
static std::vector<__u64> sync_flags;
static void* mmap(void*, size_t, int, int, int, int) { ++mmap_calls; return mapped_data; }
static int munmap(void*, size_t) { ++unmap_calls; return 0; }
static int ioctl(int, int, dma_buf_sync* sync) {
    sync_flags.push_back(sync->flags);
    if (fail_start && (sync->flags & DMA_BUF_SYNC_START)) { errno = EINTR; return -1; }
    return 0;
}
#include "pipewire_map_extracted.inc"

template<class Map> bool run(const char* name) {
    uint8_t supplied[32]{};
    for (int scenario = 0; scenario < 3; ++scenario) {
        mmap_calls = unmap_calls = 0; sync_flags.clear();
        fail_start = scenario == 2;
        spa_data data {scenario == 0 ? supplied : nullptr, SPA_DATA_DmaBuf, 42, 32, nullptr};
        bool got_pointer = false;
        {
            Map map(data, 32);
            got_pointer = map.ptr() != nullptr;
        }
        bool ok = got_pointer && (scenario == 0 ? mmap_calls == 0 && unmap_calls == 0 && sync_flags.empty() :
            scenario == 1 ? mmap_calls == 1 && unmap_calls == 1 && sync_flags.size() == 2 &&
                sync_flags[0] == (DMA_BUF_SYNC_READ | DMA_BUF_SYNC_START) && sync_flags[1] == (DMA_BUF_SYNC_READ | DMA_BUF_SYNC_END) :
                mmap_calls == 1 && unmap_calls == 1 && sync_flags.size() == 1 &&
                sync_flags[0] == (DMA_BUF_SYNC_READ | DMA_BUF_SYNC_START));
        std::printf("%s case=%d pointer=%d mmap=%d unmap=%d sync_calls=%zu %s\n",
                    name, scenario, got_pointer, mmap_calls, unmap_calls, sync_flags.size(), ok ? "PASS" : "FAIL");
        if (!ok) return false;
    }
    return true;
}
int main() { return run<upstream::ScopedBufferMap>("upstream") && run<local::ScopedBufferMap>("local") ? 0 : 1; }
