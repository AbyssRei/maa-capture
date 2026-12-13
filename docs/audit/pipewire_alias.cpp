#include "maa-capture/Image.hpp"
#include "MaaUtils/Logger.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>

// Actual backend methods and local Image, but fake SPA buffers, wait and Mat.
// Mat::create models documented OpenCV same-size reuse; it is not OpenCV.
using mws::Image;
namespace cv {
struct Mat {
    Image storage;
    uint8_t* data = nullptr;
    bool empty() const { return storage.empty(); }
    void create(int h, int w, int channels) {
        if (storage.rows != h || storage.cols != w || storage.channels() != channels || storage.empty()) storage = Image(h, w, channels);
        data = storage.data;
    }
    uint8_t* ptr(int row) { return storage.data + row * storage.step; }
};
inline void cvtColor(const Mat& source, Mat& dest, int) {
    mws::cvt_color(source.storage, dest.storage, mws::COLOR_RGB2BGR);
    dest.data = dest.storage.data;
}
}
#define CV_8UC(channels) (channels)
enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr, fake_rgb, fake_unsupported_four_bytes };
using mws::ColorConversionCode;
using mws::COLOR_NONE;
struct SpaFormatInfo { int channels = 3, cv_conversion = -1; ColorConversionCode conversion = COLOR_NONE; };
static const SpaFormatInfo* spa_format_info(spa_video_format format) {
    static SpaFormatInfo bgr;
    static SpaFormatInfo rgb {3, 1, mws::COLOR_RGB2BGR};
    return format == fake_bgr ? &bgr : format == fake_rgb ? &rgb : nullptr;
}
constexpr uint32_t SPA_PARAM_Format = 1;
struct spa_pod { uint32_t width, height; spa_video_format format; };
static void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) { w = p->width; h = p->height; f = p->format; }
static void pw_thread_loop_signal(void*, bool) {}
// Named fields model SPA semantics; this is not the ABI layout of spa_chunk.
struct spa_chunk { int32_t stride = 0; uint32_t offset = 0, size = 0, flags = 0; };
struct spa_data { spa_chunk* chunk; void* data; };
struct spa_buffer { spa_data* datas; };
static size_t requested_map_size = 0;
struct ScopedBufferMap { void* data; ScopedBufferMap(const spa_data& d, size_t size) : data(d.data) { requested_map_size = size; } void* ptr() const { return data; } };
struct LoopLocker { explicit LoopLocker(void*) {} void unlock() {} };
static int pw_stream_set_active(void*, bool) { return 0; }

namespace upstream_probe {
struct PipeWireScreencap {
    bool connected_ = true, wait_result = true;
    int frame_timeout_count_ = 0, frame_width_ = 2, frame_height_ = 1;
    void* pw_thread_loop_ = nullptr; void* pw_stream_ = nullptr;
    cv::Mat latest_frame_; spa_video_format frame_format_ = fake_bgr;
    bool wait_for_frame_locked(int) { return wait_result; }
    bool screencap(cv::Mat&); bool copy_raw_frame(const spa_buffer*);
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*);
};
}
namespace local_probe {
struct PipeWireScreencap {
    bool connected_ = true, wait_result = true;
    int frame_timeout_count_ = 0, frame_width_ = 2, frame_height_ = 1;
    void* pw_thread_loop_ = nullptr; void* pw_stream_ = nullptr;
    Image latest_frame_; spa_video_format frame_format_ = fake_bgr;
    bool init() { return false; }
    bool wait_for_frame_locked(int) { return wait_result; }
    std::optional<Image> capture_image(); bool copy_raw_frame(const spa_buffer*);
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*);
};
}
#include "pipewire_reconnect_extracted.inc"
#include "pipewire_copy_extracted.inc"
#include "pipewire_format_extracted.inc"

int main() {
    uint8_t bytes[6]; std::memset(bytes, 0x11, sizeof(bytes));
    spa_chunk chunk{6}; spa_data data{&chunk, bytes}; spa_buffer buffer{&data};
    upstream_probe::PipeWireScreencap upstream; local_probe::PipeWireScreencap local;
    if (!upstream.copy_raw_frame(&buffer) || !local.copy_raw_frame(&buffer)) return 1;
    cv::Mat upstream_old;
    auto local_old = local.capture_image();
    if (!upstream.screencap(upstream_old) || !local_old || upstream_old.data[0] != 0x11 || local_old->data[0] != 0x11) return 2;
    Image pending_clone = local_old->clone();
    pending_clone.data[0] = 0x55;
    if (local.latest_frame_.data[0] != 0x11) return 3;
    std::memset(bytes, 0x22, sizeof(bytes));
    if (!upstream.copy_raw_frame(&buffer) || !local.copy_raw_frame(&buffer)) return 4;
    if (upstream_old.data[0] != 0x22 || local_old->data[0] != 0x11) return 5;
    auto local_new = local.capture_image();
    if (!local_new || local_new->data[0] != 0x22) return 6;
    local_new->data[0] = 0x77;
    local.wait_result = false;
    auto replay = local.capture_image();
    if (!replay || replay->data[0] != 0x77) return 7;
    upstream_probe::PipeWireScreencap old_upstream;
    local_probe::PipeWireScreencap old_local;
    const uint8_t sample[6] = {0x11, 0x22, 0x33, 0x11, 0x22, 0x33};
    std::memcpy(bytes, sample, sizeof(bytes));
    if (!old_upstream.copy_raw_frame(&buffer) || !old_local.copy_raw_frame(&buffer)) return 8;
    spa_pod new_format {2, 1, fake_rgb};
    upstream_probe::PipeWireScreencap::pw_on_stream_param_changed(&old_upstream, SPA_PARAM_Format, &new_format);
    local_probe::PipeWireScreencap::pw_on_stream_param_changed(&old_local, SPA_PARAM_Format, &new_format);
    old_upstream.wait_result = old_local.wait_result = false;
    cv::Mat up_replay; auto local_replay = old_local.capture_image();
    if (!old_upstream.screencap(up_replay) || !local_replay) return 9;
    for (auto* pixel : {up_replay.data, local_replay->data})
        if (pixel[0] != 0x33 || pixel[1] != 0x22 || pixel[2] != 0x11) return 10;
    std::puts("Same-size next sample: upstream Mat shim changes old image; local old image remains unchanged");
    std::puts("Local BGR backend image mutation changes replay; explicitly cloned pending image is isolated");
    std::puts("Renegotiate BGR to RGB without new sample: both deliver old BGR bytes with R/B swapped");
    {
        // Simulate an unrecognized four-byte format arriving after a BGR format.
        // The new bytes and buffer are large enough for every read.
        upstream_probe::PipeWireScreencap u; local_probe::PipeWireScreencap l;
        spa_pod unsupported {2, 1, fake_unsupported_four_bytes};
        upstream_probe::PipeWireScreencap::pw_on_stream_param_changed(&u, SPA_PARAM_Format, &unsupported);
        local_probe::PipeWireScreencap::pw_on_stream_param_changed(&l, SPA_PARAM_Format, &unsupported);
        uint8_t four_byte_pixels[] = {10, 20, 30, 40, 50, 60, 70, 80};
        spa_chunk c{8, 0, 8, 0}; spa_data d{&c, four_byte_pixels}; spa_buffer b{&d};
        if (!u.copy_raw_frame(&b) || !l.copy_raw_frame(&b)) return 23;
        const uint8_t interpreted[] = {10, 20, 30, 40, 50, 60};
        if (std::memcmp(u.latest_frame_.data, interpreted, 6) ||
            std::memcmp(l.latest_frame_.data, interpreted, 6)) return 24;
        cv::Mat delivered_upstream; auto delivered_local = l.capture_image();
        if (!u.screencap(delivered_upstream) || !delivered_local ||
            std::memcmp(delivered_upstream.data, interpreted, 6) ||
            std::memcmp(delivered_local->data, interpreted, 6)) return 25;
        std::puts("Unsupported four-byte format then buffer: both use old three-byte layout and deliver 10,20,30,40,50,60");
    }
    {
        uint8_t data_bytes[] = {0xa1, 0xa2, 0xa3, 1, 2, 3, 4, 5, 6};
        spa_chunk offset_chunk{6, 3, 6, 0};
        spa_data offset_data{&offset_chunk, data_bytes}; spa_buffer offset_buffer{&offset_data};
        upstream_probe::PipeWireScreencap u; local_probe::PipeWireScreencap l;
        if (!u.copy_raw_frame(&offset_buffer) || !l.copy_raw_frame(&offset_buffer)) return 11;
        if (std::memcmp(u.latest_frame_.data, data_bytes, 6) || std::memcmp(l.latest_frame_.data, data_bytes, 6)) return 12;
        std::puts("chunk offset 3: both copy first six bytes, including three bytes before valid data");
        offset_chunk.offset = 0; offset_chunk.size = 3;
        if (!u.copy_raw_frame(&offset_buffer) || !l.copy_raw_frame(&offset_buffer)) return 13;
        if (std::memcmp(u.latest_frame_.data, data_bytes, 6) || std::memcmp(l.latest_frame_.data, data_bytes, 6)) return 14;
        std::puts("chunk size 3: both accept and copy six bytes, with all reads inside the test allocation");
        offset_chunk.size = 6;
        for (uint32_t flag : {1u, 2u}) { // Simulated SPA_CHUNK_FLAG_CORRUPTED and EMPTY.
            offset_chunk.flags = flag;
            if (!u.copy_raw_frame(&offset_buffer) || !l.copy_raw_frame(&offset_buffer)) return 15;
            if (u.latest_frame_.data[0] != 0xa1 || l.latest_frame_.data[0] != 0xa1) return 16;
        }
        std::puts("corrupted/empty flags: both accept and copy unchanged bytes");
    }
    {
        uint8_t data_bytes[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
        spa_chunk short_stride{3, 0, 9, 0};
        spa_data d{&short_stride, data_bytes}; spa_buffer b{&d};
        upstream_probe::PipeWireScreencap u; local_probe::PipeWireScreencap l;
        u.frame_height_ = l.frame_height_ = 2;
        const uint8_t expected[] = {1, 2, 3, 4, 5, 6, 4, 5, 6, 7, 8, 9};
        if (!u.copy_raw_frame(&b) || requested_map_size != 6 || std::memcmp(u.latest_frame_.data, expected, sizeof(expected))) return 17;
        if (!l.copy_raw_frame(&b) || requested_map_size != 6 || std::memcmp(l.latest_frame_.data, expected, sizeof(expected))) return 18;
        std::puts("stride 3 for 6-byte rows: both accept overlapping rows; test allocation contains all 9 bytes read");
        uint8_t compact[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        d.data = compact; short_stride.stride = 6; short_stride.size = sizeof(compact);
        if (!u.copy_raw_frame(&b) || requested_map_size != 12 || std::memcmp(u.latest_frame_.data, compact, sizeof(compact))) return 21;
        if (!l.copy_raw_frame(&b) || requested_map_size != 12 || std::memcmp(l.latest_frame_.data, compact, sizeof(compact))) return 22;
        std::puts("stride 6 control: both copy the two packed rows");
        d.data = data_bytes;
        u.frame_height_ = l.frame_height_ = 1;
        short_stride.stride = -6;
        if (!u.copy_raw_frame(&b) || requested_map_size != 4294967290ULL) return 19;
        if (!l.copy_raw_frame(&b) || requested_map_size != 4294967290ULL) return 20;
        std::puts("stride -6, one row: both pass 4294967290 as mapping length and succeed with the fake existing pointer; only six bytes read");
    }
    return 0;
}
