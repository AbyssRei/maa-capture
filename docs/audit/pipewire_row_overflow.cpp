// Original format callback and frame-copy methods with a map that always
// fails. No large frame is allocated or accessed. Run the overflow cases only
// in a separate process with signed-integer-overflow sanitizer enabled.
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <utility>
#include "MaaUtils/Logger.h"

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgra };
constexpr uint32_t SPA_PARAM_Format = 1;
struct spa_pod { uint32_t width, height; spa_video_format format; };
void parse_video_format(const spa_pod* p, uint32_t& w, uint32_t& h, spa_video_format& f) {
    w = p->width; h = p->height; f = p->format;
}
struct SpaFormatInfo { int channels; };
const SpaFormatInfo* spa_format_info(spa_video_format f) {
    static SpaFormatInfo bgra {4}; return f == fake_bgra ? &bgra : nullptr;
}
void pw_thread_loop_signal(void*, bool) {}
struct spa_chunk { int32_t stride = 0; };
struct spa_data { spa_chunk* chunk = nullptr; };
struct spa_buffer { spa_data* datas = nullptr; };
static size_t requested_map_size = 0;
struct ScopedBufferMap {
    ScopedBufferMap(const spa_data&, size_t size) { requested_map_size = size; }
    void* ptr() const { return nullptr; }
};
struct Image {
    uint8_t* data = nullptr;
    size_t step = 0;
    Image() = default;
    Image(int, int, int) {}
};
namespace cv {
struct Mat {
    uint8_t* data = nullptr;
    void create(int, int, int) {}
    uint8_t* ptr(int) { return data; }
};
}
#define CV_8UC(channels) (channels)
#define DECLARE_PROBE(ns, frame_type) \
namespace ns { \
struct PipeWireScreencap { \
    int frame_width_ = 0, frame_height_ = 0; \
    spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; \
    void* pw_thread_loop_ = nullptr; frame_type latest_frame_; \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); \
    bool copy_raw_frame(const spa_buffer*); \
}; \
}
DECLARE_PROBE(upstream_probe, cv::Mat)
DECLARE_PROBE(local_probe, Image)
#include "pipewire_copy_extracted.inc"
#include "pipewire_format_extracted.inc"

template<class T> bool probe(uint32_t width) {
    T capture;
    const spa_pod format {width, 1, fake_bgra};
    T::pw_on_stream_param_changed(&capture, SPA_PARAM_Format, &format);
    if (capture.frame_width_ != static_cast<int>(width) || capture.frame_height_ != 1) return false;
    spa_chunk chunk; spa_data data {&chunk}; spa_buffer buffer {&data};
    requested_map_size = 0;
    if (capture.copy_raw_frame(&buffer)) return false;
    std::printf("accepted_width=%u requested_map_size=%zu\n", width, requested_map_size);
    return requested_map_size == static_cast<size_t>(width) * 4;
}
int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const int side = std::atoi(argv[1]);
    const auto width = static_cast<uint32_t>(std::strtoul(argv[2], nullptr, 10));
    if (width == 0 || width > INT32_MAX || (side != 0 && side != 1)) return 2;
    return (side ? probe<local_probe::PipeWireScreencap>(width)
                 : probe<upstream_probe::PipeWireScreencap>(width)) ? 0 : 1;
}
