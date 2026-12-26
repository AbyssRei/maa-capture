#define _GNU_SOURCE
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/buffers.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* The working directory is a private scenario directory. Commands are files:
 * switch, resize, and feed. Exactly one buffer is produced until feed exists. */
static struct pw_main_loop *main_loop;
static struct pw_stream *stream;
static struct spa_video_info_raw current;
enum Stage { INITIAL_BGRA, SWITCHED_RGBA, RESIZED_BGRA, RESTORED_BGRA, LIMITED_BGRA };
static enum Stage stage = INITIAL_BGRA;
static int sent, size;
static uint32_t node;
static long last_trigger;

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "producer:%d: %s\n", __LINE__, #x); exit(1); \
} } while (0)

static long monotonic_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static const struct spa_pod *make_format(struct spa_pod_builder *b, enum Stage which)
{
    struct spa_video_info_raw info = {
        .format = which == SWITCHED_RGBA ? SPA_VIDEO_FORMAT_RGBA : SPA_VIDEO_FORMAT_BGRA,
        .size = { which == RESIZED_BGRA ? 96 : 64, which == RESIZED_BGRA ? 54 : 48 },
        .framerate = { 30, 1 },
        .color_range = which == LIMITED_BGRA ? SPA_VIDEO_COLOR_RANGE_16_235 : SPA_VIDEO_COLOR_RANGE_0_255,
    };
    return spa_format_video_raw_build(b, SPA_PARAM_EnumFormat, &info);
}

static void state_changed(void *data, enum pw_stream_state old,
                          enum pw_stream_state state, const char *error)
{
    (void)data; (void)old;
    printf("state=%s %s\n", pw_stream_state_as_string(state), error ? error : "");
    CHECK(state != PW_STREAM_STATE_ERROR);
}

static void param_changed(void *data, uint32_t id, const struct spa_pod *param)
{
    (void)data;
    if (id != SPA_PARAM_Format) return;
    if (!param) { printf("format=null\n"); return; }
    CHECK(spa_format_video_raw_parse(param, &current) >= 0);
    CHECK(current.format == SPA_VIDEO_FORMAT_RGBA || current.format == SPA_VIDEO_FORMAT_BGRA);
    printf("range=%u\n", current.color_range);
    printf("format=%s %ux%u\n", current.format == SPA_VIDEO_FORMAT_RGBA ? "RGBA" : "BGRA",
           current.size.width, current.size.height);
    int stride = current.size.width * 4;
    size = stride * current.size.height;
    uint8_t bytes[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(bytes, sizeof bytes);
    const struct spa_pod *params[] = {
        spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
            SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 16),
            SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
            SPA_PARAM_BUFFERS_size, SPA_POD_Int(size),
            SPA_PARAM_BUFFERS_stride, SPA_POD_Int(stride),
            SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(1 << SPA_DATA_MemFd))
    };
    CHECK(pw_stream_update_params(stream, params, 1) >= 0);
}

static void add_buffer(void *data, struct pw_buffer *buffer)
{
    (void)data;
    struct spa_data *a = buffer->buffer->datas;
    CHECK(a->type & (1 << SPA_DATA_MemFd));
    int fd = memfd_create("synthetic", MFD_CLOEXEC);
    CHECK(fd >= 0 && size > 0 && ftruncate(fd, size) == 0);
    a->type = SPA_DATA_MemFd; a->fd = fd; a->maxsize = size;
    a->mapoffset = 0; a->flags = SPA_DATA_FLAG_READWRITE;
    a->data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    CHECK(a->data != MAP_FAILED);
}

static void remove_buffer(void *data, struct pw_buffer *buffer)
{
    (void)data;
    struct spa_data *a = buffer->buffer->datas;
    munmap(a->data, a->maxsize);
    close(a->fd);
}

static void process(void *data)
{
    (void)data;
    struct pw_buffer *buffer = pw_stream_dequeue_buffer(stream);
    if (!buffer) return;
    struct spa_data *a = buffer->buffer->datas;
    int count = current.size.width * current.size.height;
    CHECK(a->type == SPA_DATA_MemFd && a->data && count > 0 && a->maxsize >= count * 4);
    ++sent;
    uint32_t *pixels = a->data;
    // Negative control: reverse only the outer channels, keeping the sequence intact.
    const int reverse = access("wrong-order", F_OK) == 0;
    const uint32_t seq = sent & 255;
    for (int i = 0; i < count; ++i) {
        const uint32_t pattern = i % 251;
        const uint32_t outer = reverse ? (seq << 16) | pattern : (pattern << 16) | seq;
        pixels[i] = 0xff000000u | ((seq ^ 0x5a) << 8) | outer;
    }
    a->chunk->size = count * 4; a->chunk->stride = current.size.width * 4;
    a->chunk->offset = 0; a->chunk->flags = 0;
    printf("TX %d\n", sent);
    CHECK(pw_stream_queue_buffer(stream, buffer) >= 0);
}

static const struct pw_stream_events events = {
    PW_VERSION_STREAM_EVENTS, .state_changed = state_changed,
    .param_changed = param_changed, .add_buffer = add_buffer,
    .remove_buffer = remove_buffer, .process = process,
};

static void tick(void *data, uint64_t expirations)
{
    (void)data; (void)expirations;
    enum pw_stream_state state = pw_stream_get_state(stream, NULL);
    if (!node && state == PW_STREAM_STATE_PAUSED) {
        node = pw_stream_get_node_id(stream);
        CHECK(node != PW_ID_ANY);
        printf("target=%u\n", node);
    }
    static unsigned phase;
    char command[40];
    snprintf(command, sizeof(command), "phase%u", phase + 1);
    if (node && access(command, F_OK) == 0) {
        ++phase;
        CHECK(pw_stream_set_active(stream, phase % 2 == 0) >= 0);
        return;
    }
    if (phase % 2 || !node || state != PW_STREAM_STATE_STREAMING) return;
    enum Stage next = stage;
    if (stage == INITIAL_BGRA) {
        if (access("resize", F_OK) == 0) next = RESIZED_BGRA;
        else if (access("switch", F_OK) == 0) next = SWITCHED_RGBA;
        else if (access("limited", F_OK) == 0) next = LIMITED_BGRA;
    } else if (stage == SWITCHED_RGBA && access("restore", F_OK) == 0) {
        next = RESTORED_BGRA;
    }
    if (next != stage) {
        stage = next;
        uint8_t bytes[512];
        struct spa_pod_builder b = SPA_POD_BUILDER_INIT(bytes, sizeof bytes);
        const struct spa_pod *param = make_format(&b, stage);
        CHECK(pw_stream_update_params(stream, &param, 1) >= 0);
        return;
    }
    if (access("hold-first", F_OK) == 0 && access("feed", F_OK) != 0) return;
    snprintf(command, sizeof(command), "send%d", sent + 1);
    if ((!sent || access("feed", F_OK) == 0 || access(command, F_OK) == 0) &&
        monotonic_ms() - last_trigger >= 60) {
        CHECK(pw_stream_is_driving(stream));
        printf("trigger after frame=%d\n", sent);
        CHECK(pw_stream_trigger_process(stream) >= 0);
        last_trigger = monotonic_ms();
    }
}

// Independent registry observer: a final pw-dump cannot see a short-lived Link.
static struct pw_core *observer;
static int sync_seq;
static void observe(void *data, uint32_t id, uint32_t permissions, const char *type,
                    uint32_t version, const struct spa_dict *props)
{
    (void)data; (void)permissions; (void)version;
    if (!strcmp(type, PW_TYPE_INTERFACE_Link)) {
        const char *out = props ? spa_dict_lookup(props, PW_KEY_LINK_OUTPUT_NODE) : NULL;
        const char *in = props ? spa_dict_lookup(props, PW_KEY_LINK_INPUT_NODE) : NULL;
        printf("link=%u output=%s input=%s\n", id, out ? out : "unknown", in ? in : "unknown");
    } else if (!strcmp(type, PW_TYPE_INTERFACE_Node)) {
        const char *cls = props ? spa_dict_lookup(props, PW_KEY_MEDIA_CLASS) : NULL;
        if (cls && !strcmp(cls, "Stream/Input/Video")) printf("receiver=%u\n", id);
    }
}
static void synced(void *data, uint32_t id, int seq)
{
    (void)data;
    if (id == PW_ID_CORE && seq == sync_seq) puts("synced");
}
static void barrier(void *data, uint64_t expirations)
{
    (void)data; (void)expirations;
    static int sent_sync;
    if (!sent_sync && !access("sync", F_OK)) {
        sent_sync = 1;
        sync_seq = pw_core_sync(observer, PW_ID_CORE, sync_seq);
        CHECK(sync_seq >= 0);
    }
}
static void watch_graph(struct pw_loop *loop)
{
    struct pw_context *context = pw_context_new(loop, NULL, 0);
    CHECK(context);
    observer = pw_context_connect(context, NULL, 0);
    CHECK(observer);
    struct pw_registry *registry = pw_core_get_registry(observer, PW_VERSION_REGISTRY, 0);
    CHECK(registry);
    struct spa_hook registry_hook = {0}, core_hook = {0};
    const struct pw_registry_events globals = { .version = PW_VERSION_REGISTRY_EVENTS, .global = observe };
    const struct pw_core_events events = { .version = PW_VERSION_CORE_EVENTS, .done = synced };
    CHECK(pw_registry_add_listener(registry, &registry_hook, &globals, NULL) >= 0);
    CHECK(pw_core_add_listener(observer, &core_hook, &events, NULL) >= 0);
    sync_seq = pw_core_sync(observer, PW_ID_CORE, 0);
    CHECK(sync_seq >= 0);
    struct spa_source *timer = pw_loop_add_timer(loop, barrier, NULL);
    struct timespec interval = { 0, 10000000 };
    CHECK(timer && pw_loop_update_timer(loop, timer, &interval, &interval, false) >= 0);
    pw_main_loop_run(main_loop);
}

int main(int argc, char **argv)
{
    setbuf(stdout, NULL);
    pw_init(&argc, &argv);
    main_loop = pw_main_loop_new(NULL);
    CHECK(main_loop);
    struct pw_loop *loop = pw_main_loop_get_loop(main_loop);
    if (argc == 2 && !strcmp(argv[1], "watch")) {
        watch_graph(loop);
        return 0;
    }
    stream = pw_stream_new_simple(loop, "controlled-video",
        pw_properties_new(PW_KEY_MEDIA_CLASS, "Video/Source", PW_KEY_NODE_NAME, "isolated.synthetic",
                          PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Playback", NULL),
        &events, NULL);
    CHECK(stream);
    uint8_t bytes[512];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(bytes, sizeof bytes);
    const struct spa_pod *param = make_format(&b, INITIAL_BGRA);
    CHECK(pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                            PW_STREAM_FLAG_DRIVER | PW_STREAM_FLAG_ALLOC_BUFFERS, &param, 1) >= 0);
    struct spa_source *timer = pw_loop_add_timer(loop, tick, NULL);
    struct timespec interval = { 0, 10000000 };
    pw_loop_update_timer(loop, timer, &interval, &interval, false);
    pw_main_loop_run(main_loop);
    pw_loop_destroy_source(loop, timer);
    pw_stream_destroy(stream);
    pw_main_loop_destroy(main_loop);
    pw_deinit();
    return 0;
}
