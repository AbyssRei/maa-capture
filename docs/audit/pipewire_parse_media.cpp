// Exact fixed parsers and callbacks; SPA objects and parsing APIs are controlled stand-ins.
#include "MaaUtils/Logger.h"
#include <cstdint>
#include <cstdio>

enum spa_video_format { SPA_VIDEO_FORMAT_UNKNOWN, fake_bgr, fake_unsupported };
constexpr int SPA_MEDIA_TYPE_video = 1, SPA_MEDIA_SUBTYPE_raw = 2;
constexpr int SPA_FORMAT_VIDEO_size = 3, SPA_FORMAT_VIDEO_format = 4;
constexpr int SPA_TYPE_Rectangle = 5, SPA_TYPE_Id = 6, SPA_PARAM_Format = 7;
struct spa_rectangle { uint32_t width, height; };
struct spa_pod { int type; spa_rectangle rect; uint32_t id; };
struct spa_pod_prop { int key; spa_pod value; };
struct spa_pod_object { spa_pod_prop props[2]; int media_type, subtype; bool parse_ok; };
struct spa_video_info { int media_type, media_subtype; struct { struct { spa_rectangle size; int format; } raw; } info; };
static int spa_format_parse(const spa_pod* p, int* type, int* subtype) {
    auto* o = reinterpret_cast<const spa_pod_object*>(p); *type = o->media_type; *subtype = o->subtype; return o->parse_ok ? 0 : -1;
}
static int spa_format_video_raw_parse(const spa_pod*, decltype(spa_video_info::info.raw)*) { return -1; }
static bool spa_pod_is_choice(const spa_pod*) { return false; }
static bool spa_pod_is_rectangle(const spa_pod* p) { return p->type == SPA_TYPE_Rectangle; }
static bool spa_pod_is_id(const spa_pod* p) { return p->type == SPA_TYPE_Id; }
#define SPA_POD_OBJECT_FOREACH(obj, prop) for (prop = (obj)->props; prop != (obj)->props + 2; ++prop)
#define SPA_POD_CHOICE_VALUE_TYPE(p) ((p)->type)
#define SPA_POD_CHOICE_VALUES(p) (&(p)->rect)
#define SPA_POD_BODY(p) ((p)->type == SPA_TYPE_Id ? static_cast<void*>(const_cast<uint32_t*>(&(p)->id)) : static_cast<void*>(const_cast<spa_rectangle*>(&(p)->rect)))
#include "pipewire_parser_extracted.inc"

struct SpaFormatInfo {};
static const SpaFormatInfo* spa_format_info(spa_video_format f) { static SpaFormatInfo info; return f == fake_bgr ? &info : nullptr; }
struct pw_thread_loop { int signals = 0; };
static void pw_thread_loop_signal(pw_thread_loop* p, bool) { ++p->signals; }
#define DECLARE_PROBE(ns) namespace ns { struct PipeWireScreencap { \
    pw_thread_loop loop; pw_thread_loop* pw_thread_loop_ = &loop; \
    int frame_width_ = 0, frame_height_ = 0; spa_video_format frame_format_ = SPA_VIDEO_FORMAT_UNKNOWN; \
    static void pw_on_stream_param_changed(void*, uint32_t, const spa_pod*); }; }
DECLARE_PROBE(upstream_probe)
DECLARE_PROBE(local_probe)
#include "pipewire_format_extracted.inc"

template<class T> bool check(const char* name, int media_type, int subtype, bool parse_ok, bool valid_size) {
    T cap;
    spa_pod_object obj {{{SPA_FORMAT_VIDEO_size, {SPA_TYPE_Rectangle, {valid_size ? 640u : 0u, 480}, 0}},
                         {SPA_FORMAT_VIDEO_format, {SPA_TYPE_Id, {}, fake_bgr}}}, media_type, subtype, parse_ok};
    T::pw_on_stream_param_changed(&cap, SPA_PARAM_Format, reinterpret_cast<const spa_pod*>(&obj));
    std::printf("%s type=%d subtype=%d parse=%d size=%d accepted=%d %dx%d\n", name, media_type, subtype, parse_ok, valid_size,
                cap.loop.signals, cap.frame_width_, cap.frame_height_);
    return cap.loop.signals == (valid_size ? 1 : 0);
}
template<class T> bool check_renegotiation(const char* name, bool unsupported) {
    T cap;
    spa_pod_object obj {{{SPA_FORMAT_VIDEO_size, {SPA_TYPE_Rectangle, {640, 480}, 0}},
                         {SPA_FORMAT_VIDEO_format, {SPA_TYPE_Id, {}, fake_bgr}}}, 1, 2, true};
    T::pw_on_stream_param_changed(&cap, SPA_PARAM_Format, reinterpret_cast<const spa_pod*>(&obj));
    obj.props[0].value.rect = {unsupported ? 800u : 0u, 600};
    obj.props[1].value.id = unsupported ? fake_unsupported : fake_bgr;
    T::pw_on_stream_param_changed(&cap, SPA_PARAM_Format, reinterpret_cast<const spa_pod*>(&obj));
    std::printf("%s renegotiation=%s signals=%d retained=%dx%d format=%d\n", name,
                unsupported ? "unsupported" : "zero-width", cap.loop.signals,
                cap.frame_width_, cap.frame_height_, cap.frame_format_);
    return cap.loop.signals == 1 && cap.frame_width_ == 640 && cap.frame_height_ == 480 && cap.frame_format_ == fake_bgr;
}
int main() {
    for (int type : {SPA_MEDIA_TYPE_video, 99}) for (int subtype : {SPA_MEDIA_SUBTYPE_raw, 99}) for (bool parse_ok : {false, true})
        for (bool valid : {false, true})
            if (!check<upstream_probe::PipeWireScreencap>("upstream", type, subtype, parse_ok, valid) ||
                !check<local_probe::PipeWireScreencap>("local", type, subtype, parse_ok, valid)) return 1;
    for (bool unsupported : {false, true})
        if (!check_renegotiation<upstream_probe::PipeWireScreencap>("upstream", unsupported) ||
            !check_renegotiation<local_probe::PipeWireScreencap>("local", unsupported)) return 1;
}
