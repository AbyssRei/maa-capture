// Original mapping and copy methods on simulated file data. No actual mmap,
// DMA-BUF, PipeWire daemon, or OpenCV binary is used.
#include "maa-capture/Image.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>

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
struct spa_chunk { int32_t stride = 0; uint32_t size = 0; };
struct spa_data {
    void* data = nullptr; int type = 0, fd = -1; uint32_t maxsize = 0;
    spa_chunk* chunk = nullptr; uint32_t mapoffset = 0;
};
struct spa_buffer { spa_data* datas; uint32_t n_datas = 1; };
static uint8_t fake_file[8192] {};
static int mmap_calls = 0, unmap_calls = 0, last_offset = -1;
static void* mmap(void*, size_t size, int, int, int, int offset) {
    ++mmap_calls; last_offset = offset;
    if (offset < 0 || static_cast<size_t>(offset) + size > sizeof(fake_file)) return MAP_FAILED;
    return fake_file + offset;
}
static int munmap(void*, size_t) { ++unmap_calls; return 0; }
static int ioctl(int, int, dma_buf_sync*) { return 0; }
#include "pipewire_map_extracted.inc"

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr };
struct SpaFormatInfo { int channels; };
const SpaFormatInfo* spa_format_info(spa_video_format f) {
    static SpaFormatInfo bgr {3}; return f == fake_bgr ? &bgr : nullptr;
}
namespace cv {
struct Mat {
    mws::Image storage;
    uint8_t* data = nullptr;
    void create(int h, int w, int channels) { storage = mws::Image(h, w, channels); data = storage.data; }
    uint8_t* ptr(int row) { return data + row * storage.step; }
};
}
#define CV_8UC(channels) (channels)
namespace upstream_probe {
using ScopedBufferMap = upstream::ScopedBufferMap;
struct PipeWireScreencap {
    int frame_width_ = 1, frame_height_ = 1;
    spa_video_format frame_format_ = fake_bgr;
    cv::Mat latest_frame_;
    bool copy_raw_frame(const spa_buffer*);
};
}
namespace local_probe {
using ScopedBufferMap = local::ScopedBufferMap;
using mws::Image;
struct PipeWireScreencap {
    int frame_width_ = 1, frame_height_ = 1;
    spa_video_format frame_format_ = fake_bgr;
    Image latest_frame_;
    bool copy_raw_frame(const spa_buffer*);
};
}
#include "pipewire_copy_extracted.inc"

template<class T> bool run(const char* name, int type, int scenario) {
    spa_chunk chunk {3, 3};
    const bool supplied = scenario == 2;
    const uint32_t offset = scenario == 0 ? 0 : 4096;
    spa_data data {supplied ? fake_file + 4096 : nullptr, type, 42, 3, &chunk, offset};
    spa_buffer buffer {&data};
    mmap_calls = unmap_calls = 0; last_offset = -1;
    T capture;
    if (!capture.copy_raw_frame(&buffer)) return false;
    const uint8_t* got = capture.latest_frame_.data;
    const uint8_t expected_zero[] = {1, 2, 3};
    const uint8_t expected_page[] = {11, 22, 33};
    const auto* expected_observed = supplied ? expected_page : expected_zero;
    const bool ok = std::memcmp(got, expected_observed, 3) == 0 &&
        (supplied ? mmap_calls == 0 && unmap_calls == 0 : mmap_calls == 1 && unmap_calls == 1 && last_offset == 0);
    std::printf("%s type=%d mapoffset=%u supplied=%d mmap_offset=%d pixel=%u,%u,%u %s\n",
        name, type, offset, supplied, last_offset, got[0], got[1], got[2], ok ? "PASS" : "FAIL");
    return ok;
}
template<class T> bool check_split_buffer(const char* name) {
    // Physical storage is large enough for the copy. Plane zero declares only
    // one byte; plane one and the trailing backing bytes have distinct values.
    uint8_t first[] {11, 77, 88}, second[] {22, 33};
    spa_chunk chunks[] {{3, 1}, {2, 2}};
    spa_data data[] {{first, SPA_DATA_MemFd, -1, 1, &chunks[0]},
                     {second, SPA_DATA_MemFd, -1, 2, &chunks[1]}};
    spa_buffer buffer {data, 2};
    T capture;
    if (!capture.copy_raw_frame(&buffer)) return false;
    const auto* got = capture.latest_frame_.data;
    std::printf("%s synthetic split buffer: n_datas=%u pixel=%u,%u,%u\n", name, buffer.n_datas, got[0], got[1], got[2]);
    return got[0] == 11 && got[1] == 77 && got[2] == 88;
}
int main() {
    const uint8_t first[] = {1, 2, 3}, second[] = {11, 22, 33};
    std::memcpy(fake_file, first, 3);
    std::memcpy(fake_file + 4096, second, 3);
    for (int type : {SPA_DATA_MemFd, SPA_DATA_DmaBuf}) {
        for (int scenario = 0; scenario < 3; ++scenario) {
            if (!run<upstream_probe::PipeWireScreencap>("upstream", type, scenario) ||
                !run<local_probe::PipeWireScreencap>("local", type, scenario)) return 1;
        }
    }
    return check_split_buffer<upstream_probe::PipeWireScreencap>("upstream") &&
        check_split_buffer<local_probe::PipeWireScreencap>("local") ? 0 : 1;
}
