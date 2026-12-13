// Run each side in a separate ASan process. The input deliberately truncates
// an SPA choice body; it is not evidence that PipeWire delivers such a POD.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
using ssize_t = std::ptrdiff_t;
using locale_t = void*;
#define LC_ALL_MASK 0
extern "C" locale_t newlocale(int, const char*, locale_t);
extern "C" locale_t uselocale(locale_t);
#endif
#include <spa/param/video/format-utils.h>
#include <spa/pod/iter.h>
#include "pipewire_parser_extracted.inc"

int main(int argc, char** argv) {
    if (argc != 2 || (std::strcmp(argv[1], "upstream") && std::strcmp(argv[1], "local"))) return 2;
    const size_t bytes = sizeof(spa_pod_object) + sizeof(spa_pod_prop);
    auto* object = static_cast<spa_pod_object*>(std::calloc(1, bytes));
    if (!object) return 3;
    object->pod.type = SPA_TYPE_Object;
    object->pod.size = static_cast<uint32_t>(bytes - sizeof(spa_pod));
    object->body.type = SPA_TYPE_OBJECT_Format;
    object->body.id = SPA_PARAM_Format;
    auto* prop = reinterpret_cast<spa_pod_prop*>(reinterpret_cast<uint8_t*>(object) + sizeof(*object));
    prop->key = SPA_FORMAT_VIDEO_size;
    prop->value.type = SPA_TYPE_Choice;
    prop->value.size = 0;
    std::printf("%s: invoking extracted parser on %zu-byte POD with zero-byte choice body\n", argv[1], bytes);
    std::fflush(stdout);
    uint32_t w = 0, h = 0;
    spa_video_format fmt = SPA_VIDEO_FORMAT_UNKNOWN;
    if (!std::strcmp(argv[1], "upstream")) upstream_probe::parse_video_format(&object->pod, w, h, fmt);
    else local_probe::parse_video_format(&object->pod, w, h, fmt);
    std::free(object);
    return 0;
}
