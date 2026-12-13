// Fixed backend builders/parsers and actual PipeWire 1.4.11 SPA headers.
// The stream/callback scaffolding and buffer bytes are still synthetic.
#include <cstdint>
#include <cstdio>
#include <cerrno>
#include <initializer_list>
#include <utility>
#ifdef _WIN32
// These declarations only allow unrelated SPA string helpers to compile on Windows.
// The builder/filter/parser cases below do not call the locale helpers.
#include <cstddef>
using ssize_t = std::ptrdiff_t;
using locale_t = void*;
#define LC_ALL_MASK 0
extern "C" locale_t newlocale(int, const char*, locale_t);
extern "C" locale_t uselocale(locale_t);
#endif
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>
#include <spa/pod/filter.h>
#include <spa/pod/iter.h>

// DRM's linear modifier is zero; this test does not use a DRM device.
constexpr uint64_t DRM_FORMAT_MOD_LINEAR = 0;
#include "pipewire_pod_extracted.inc"
#include "pipewire_parser_extracted.inc"

// Logger and PipeWire loop are stand-ins; the callback itself is extracted.
struct AuditLog { template<class T> AuditLog& operator<<(const T&) { return *this; } };
#define LogError AuditLog()
#define VAR(x) " value=" << (x)
struct SpaFormatInfo {};
static const SpaFormatInfo* spa_format_info(spa_video_format f) {
    static SpaFormatInfo info; return f == SPA_VIDEO_FORMAT_BGR ? &info : nullptr;
}
struct pw_thread_loop { int signals = 0; };
static void pw_thread_loop_signal(pw_thread_loop* loop, bool) { ++loop->signals; }
#define DECLARE_PROBE(ns) namespace ns { struct PipeWireScreencap { \
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; \
    int frame_width_ = 0, frame_height_ = 0; spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); }; }
DECLARE_PROBE(upstream_probe)
DECLARE_PROBE(local_probe)
#include "pipewire_format_extracted.inc"

using Builder = const spa_pod* (*)(spa_pod_builder&, bool);
using Parser = void (*)(const spa_pod*, uint32_t&, uint32_t&, spa_video_format&);

static const spa_pod* fixed_format(spa_pod_builder& b, spa_video_format format, int media, int subtype, bool include_media, bool choice = false) {
    static const spa_rectangle size {640, 480};
    static const spa_fraction rate {30, 1};
    spa_pod_frame frame;
    spa_pod_builder_push_object(&b, &frame, SPA_TYPE_OBJECT_Format, SPA_PARAM_Format);
    if (include_media)
        spa_pod_builder_add(&b, SPA_FORMAT_mediaType, SPA_POD_Id(media), SPA_FORMAT_mediaSubtype, SPA_POD_Id(subtype), 0);
    if (choice) {
        spa_pod_frame f;
        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_format, 0);
        spa_pod_builder_push_choice(&b, &f, SPA_CHOICE_None, 0);
        spa_pod_builder_id(&b, format);
        spa_pod_builder_pop(&b, &f);
        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_size, 0);
        spa_pod_builder_push_choice(&b, &f, SPA_CHOICE_None, 0);
        spa_pod_builder_rectangle(&b, size.width, size.height);
        spa_pod_builder_pop(&b, &f);
    } else {
        spa_pod_builder_add(&b, SPA_FORMAT_VIDEO_format, SPA_POD_Id(format), SPA_FORMAT_VIDEO_size, SPA_POD_Rectangle(&size), 0);
    }
    spa_pod_builder_add(&b, SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&rate), 0);
    return static_cast<const spa_pod*>(spa_pod_builder_pop(&b, &frame));
}

static int run_filter(Builder make_format, spa_video_format format, bool reverse) {
    uint8_t offer_bytes[4096], fixed_bytes[1024], result_bytes[4096];
    spa_pod_builder offer_builder = SPA_POD_BUILDER_INIT(offer_bytes, sizeof(offer_bytes));
    spa_pod_builder fixed_builder = SPA_POD_BUILDER_INIT(fixed_bytes, sizeof(fixed_bytes));
    spa_pod_builder result_builder = SPA_POD_BUILDER_INIT(result_bytes, sizeof(result_bytes));
    const spa_pod* offer = make_format(offer_builder, false);
    const spa_pod* fixed = fixed_format(fixed_builder, format, SPA_MEDIA_TYPE_video, SPA_MEDIA_SUBTYPE_raw, true);
    spa_pod* result = nullptr;
    return spa_pod_filter(&result_builder, &result, reverse ? fixed : offer, reverse ? offer : fixed);
}

template<class T>
static bool check_parser(const char* source, Parser parse, int media, int subtype, bool include_media, bool choice = false) {
    uint8_t bytes[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(bytes, sizeof(bytes));
    const spa_pod* pod = fixed_format(b, SPA_VIDEO_FORMAT_BGR, media, subtype, include_media, choice);
    uint32_t type = 0, sub = 0, width = 0, height = 0;
    spa_video_format format = SPA_VIDEO_FORMAT_UNKNOWN;
    int parse_status = spa_format_parse(pod, &type, &sub);
    spa_video_info_raw raw {};
    int raw_status = spa_format_video_raw_parse(pod, &raw);
    parse(pod, width, height, format);
    T capture;
    T::pw_on_stream_param_changed(&capture, SPA_PARAM_Format, pod);
    std::printf("%s media=%d subtype=%d present=%d choice=%d spa_parse=%d raw_parse=%d -> %ux%u format=%u callback_signals=%d\n",
                source, media, subtype, include_media, choice, parse_status, raw_status, width, height, unsigned(format), capture.loop.signals);
    if (include_media && !choice && media == SPA_MEDIA_TYPE_video && subtype == SPA_MEDIA_SUBTYPE_raw &&
        (parse_status != 2 || raw_status != 3 || raw.size.width != 640 || raw.size.height != 480 || raw.format != SPA_VIDEO_FORMAT_BGR)) return false;
    return width == 640 && height == 480 && format == SPA_VIDEO_FORMAT_BGR && capture.loop.signals == 1 &&
           capture.frame_width_ == 640 && capture.frame_height_ == 480 && capture.frame_format_ == SPA_VIDEO_FORMAT_BGR;
}

int main() {
    for (bool reverse : {false, true}) {
        for (auto item : {std::pair<const char*, Builder>{"upstream", upstream_probe::make_video_format_pod},
                          std::pair<const char*, Builder>{"local", local_probe::make_video_format_pod}}) {
            int rgb = run_filter(item.second, SPA_VIDEO_FORMAT_RGB, reverse);
            int rgba = run_filter(item.second, SPA_VIDEO_FORMAT_RGBA, reverse);
            std::printf("%s reverse=%d RGB=%d RGBA=%d\n", item.first, reverse, rgb, rgba);
            if (rgb != -EINVAL || rgba < 0) return 1;
        }
    }
#define CHECK_PARSER(ns) \
    if (!check_parser<ns::PipeWireScreencap>(#ns, ns::parse_video_format, SPA_MEDIA_TYPE_video, SPA_MEDIA_SUBTYPE_raw, true) || \
        !check_parser<ns::PipeWireScreencap>(#ns, ns::parse_video_format, SPA_MEDIA_TYPE_video, SPA_MEDIA_SUBTYPE_raw, true, true) || \
        !check_parser<ns::PipeWireScreencap>(#ns, ns::parse_video_format, SPA_MEDIA_TYPE_audio, SPA_MEDIA_SUBTYPE_raw, true) || \
        !check_parser<ns::PipeWireScreencap>(#ns, ns::parse_video_format, SPA_MEDIA_TYPE_video, SPA_MEDIA_SUBTYPE_h264, true) || \
        !check_parser<ns::PipeWireScreencap>(#ns, ns::parse_video_format, SPA_MEDIA_TYPE_video, SPA_MEDIA_SUBTYPE_raw, false)) return 2;
    CHECK_PARSER(upstream_probe)
    CHECK_PARSER(local_probe)
    return 0;
}
