// Original bind and Wlr buffer methods. Registry, memory and protocol are simulated.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>
#include <type_traits>
#include <vector>
#include "wlr_protocol_version_extracted.inc"

struct Log { template<class T> Log& operator<<(const T&) { return *this; } };
#define LogDebug Log()
#define LogError Log()
#define LogInfo Log()
#define VAR(x) (x)
#define VAR_VOIDP(x) (x)
static bool tracking_close = false, simulated_disconnected = false;
static int proxies_destroyed_after_disconnect = 0;
static void record_proxy_destroy() { if (tracking_close && simulated_disconnected) ++proxies_destroyed_after_disconnect; }
struct wl_display { ~wl_display() { if (tracking_close) simulated_disconnected = true; } };
struct wl_registry {};
struct wl_output { uint32_t id; ~wl_output() { record_proxy_destroy(); } };
struct wl_shm { ~wl_shm() { record_proxy_destroy(); } };
struct wl_seat {};
struct wl_shm_pool {};
struct wl_buffer {};
struct zwlr_screencopy_manager_v1 { ~zwlr_screencopy_manager_v1() { record_proxy_destroy(); } };
struct zwp_virtual_keyboard_manager_v1 {};
struct zwlr_virtual_pointer_manager_v1 {};
struct wl_interface { const char* name; };
#define INTERFACE(type) static wl_interface type##_interface {#type}
INTERFACE(wl_output); INTERFACE(wl_shm); INTERFACE(wl_seat); INTERFACE(zwlr_screencopy_manager_v1);
INTERFACE(zwp_virtual_keyboard_manager_v1); INTERFACE(zwlr_virtual_pointer_manager_v1);
struct wl_registry_listener {
    void (*global)(void*, wl_registry*, uint32_t, const char*, uint32_t) = nullptr;
    void (*global_remove)(void*, wl_registry*, uint32_t) = nullptr;
};
static wl_registry_listener* listener;
static void* listener_data;
static bool offer_output = true, offer_shm = true;
static uint32_t fail_output_id = 0;
static uint32_t last_screencopy_bind_version = 0;
static int null_shm_calls = 0;
static wl_registry* wl_display_get_registry(wl_display*) { return new wl_registry; }
static int wl_registry_add_listener(wl_registry*, wl_registry_listener* value, void* data) {
    listener = value; listener_data = data; return 0;
}
static void* wl_registry_bind(wl_registry*, uint32_t id, const wl_interface* type, uint32_t version) {
    if (type == &wl_output_interface) return id == fail_output_id ? nullptr : new wl_output{id};
    if (type == &wl_shm_interface) return new wl_shm;
    if (type == &wl_seat_interface) return new wl_seat;
    if (type == &zwlr_screencopy_manager_v1_interface) { last_screencopy_bind_version = version; return new zwlr_screencopy_manager_v1; }
    if (type == &zwp_virtual_keyboard_manager_v1_interface) return new zwp_virtual_keyboard_manager_v1;
    if (type == &zwlr_virtual_pointer_manager_v1_interface) return new zwlr_virtual_pointer_manager_v1;
    return nullptr;
}
static wl_shm_pool* wl_shm_create_pool(wl_shm* shm, int, int) {
    if (!shm) ++null_shm_calls;
    return new wl_shm_pool; // Avoid passing null to any real Wayland function.
}
static wl_buffer* wl_shm_pool_create_buffer(wl_shm_pool*, int, int, int, int, int) { return new wl_buffer; }
struct MemfdBuffer {
    MemfdBuffer(int, int, int) {}
    bool available() const { return true; }
    int fd() const { return 5; }
    int size() const { return 1024; }
};

#define DECLARE(NS) namespace NS { \
struct WaylandClient { \
    std::unique_ptr<wl_display> display_ = std::make_unique<wl_display>(); \
    std::unique_ptr<wl_registry> registry_; wl_registry_listener registry_listener_ {}; \
    std::shared_ptr<wl_output> output_; std::vector<std::shared_ptr<wl_output>> outputs_; \
    std::shared_ptr<wl_shm> shm_; std::shared_ptr<wl_seat> seat_; \
    std::shared_ptr<zwlr_screencopy_manager_v1> screencopy_manager_; \
    std::shared_ptr<zwp_virtual_keyboard_manager_v1> keyboard_manager_; \
    std::shared_ptr<zwlr_virtual_pointer_manager_v1> pointer_manager_; \
    std::shared_ptr<zwlr_screencopy_manager_v1> get_screencopy_manager(); \
    std::shared_ptr<wl_shm> get_shm(); \
    std::shared_ptr<wl_output> get_output(); \
    std::shared_ptr<wl_output> get_output(std::size_t); \
    bool connected_ = true, announce = true; \
    bool connected() const { return connected_; } \
    bool process_requests() { \
        if (announce) { announce = false; uint32_t id = 1; \
            if (offer_output) listener->global(listener_data, registry_.get(), id++, "wl_output", 1); \
            if (offer_shm) listener->global(listener_data, registry_.get(), id++, "wl_shm", 1); \
            listener->global(listener_data, registry_.get(), id++, "zwlr_screencopy_manager_v1", 1); \
            listener->global(listener_data, registry_.get(), id++, "zwp_virtual_keyboard_manager_v1", 1); \
            listener->global(listener_data, registry_.get(), id++, "zwlr_virtual_pointer_manager_v1", 1); \
        } return true; \
    } \
    bool bind_protocol(); void close(); \
}; \
struct WlrScreencap { \
    std::shared_ptr<WaylandClient> client_; std::shared_ptr<wl_shm> shm_; \
    std::unique_ptr<MemfdBuffer> buffer_; std::unique_ptr<wl_shm_pool> shm_pool_; std::unique_ptr<wl_buffer> buffer_obj_; \
    int buffer_width_ = 0, buffer_height_ = 0, buffer_format_ = 0, buffer_stride_ = 0; \
    bool check_buffer(int,int,int,int) const; bool create_buffer(int,int,int,int); bool close_buffer(); \
}; }
DECLARE(upstream)
DECLARE(local)
#include "wayland_bind_extracted.inc"
#include "wlr_buffer_state_extracted.inc"

template<class Client, class Capture> bool run(const char* name, bool output, bool shm) {
    offer_output = output; offer_shm = shm; null_shm_calls = 0;
    auto client = std::make_shared<Client>();
    const bool bound = client->bind_protocol();
    bool created = false;
    if (bound && output) {
        Capture capture; capture.client_ = client; capture.shm_ = client->shm_;
        created = capture.create_buffer(1, 4, 4, 16);
    }
    std::printf("%s output=%d shm=%d bind=%d create=%d null_shm_calls=%d\n", name, output, shm, bound, created, null_shm_calls);
    return bound == (output || shm) && (!bound || !output || (created && null_shm_calls == int(!shm)));
}
template<class Client> bool run_close_lifetime(const char* name, bool hold_proxies) {
    Client client;
    if (!client.bind_protocol()) return false;
    std::shared_ptr<wl_output> output;
    std::shared_ptr<wl_shm> shm;
    std::shared_ptr<zwlr_screencopy_manager_v1> manager;
    if (hold_proxies) {
        if constexpr (std::is_same_v<Client, upstream::WaylandClient>) output = client.output_;
        else output = client.outputs_.at(0);
        shm = client.shm_;
        manager = client.screencopy_manager_;
    }
    simulated_disconnected = false;
    proxies_destroyed_after_disconnect = 0;
    tracking_close = true;
    client.close();
    const bool connected_after_close = client.connected_;
    const bool live_after_close = output && shm && manager;
    output.reset(); shm.reset(); manager.reset();
    tracking_close = false;
    std::printf("%s close with external proxies=%d: disconnected=%d connected_flag=%d proxies_alive=%d destroyed_after=%d\n",
                name, hold_proxies, simulated_disconnected, connected_after_close, live_after_close, proxies_destroyed_after_disconnect);
    return simulated_disconnected && !connected_after_close && live_after_close == hold_proxies &&
           proxies_destroyed_after_disconnect == (hold_proxies ? 3 : 0);
}
int main() {
    for (unsigned advertised : {3u, 4u}) {
        upstream::WaylandClient upper;
        if (!upper.bind_protocol()) return 5;
        listener->global(listener_data, upper.registry_.get(), 42, "zwlr_screencopy_manager_v1", advertised);
        const auto upper_requested = last_screencopy_bind_version;
        local::WaylandClient lower;
        if (!lower.bind_protocol()) return 5;
        listener->global(listener_data, lower.registry_.get(), 42, "zwlr_screencopy_manager_v1", advertised);
        const auto lower_requested = last_screencopy_bind_version;
        std::printf("advertised=%u upper_client_descriptor=%u upper_requested=%u local_client_descriptor=%u local_requested=%u\n",
                    advertised, upstream_wlr_version, upper_requested, local_wlr_version, lower_requested);
        if (upstream_wlr_version != 3 || local_wlr_version != 3 || upper_requested != advertised || lower_requested != advertised) return 5;
    }
    for (bool output : {false, true}) for (bool shm : {false, true}) {
        if (!run<upstream::WaylandClient, upstream::WlrScreencap>("upstream", output, shm) ||
            !run<local::WaylandClient, local::WlrScreencap>("local", output, shm)) return 1;
    }
    offer_output = true; offer_shm = false; fail_output_id = 1;
    {
        upstream::WaylandClient upper;
        const bool upper_bound = upper.bind_protocol();
        local::WaylandClient lower;
        const bool lower_bound = lower.bind_protocol();
        if (upper_bound || !lower_bound || lower.outputs_.size() != 1 || lower.outputs_[0]) return 2;
        std::printf("failed output binding without shm: upper=%d lower=%d lower_size=%zu index0_null=%d\n",
                    upper_bound, lower_bound, lower.outputs_.size(), !lower.outputs_[0]);
    }
    offer_shm = true;
    {
        upstream::WaylandClient upper;
        if (!upper.bind_protocol() || upper.output_) return 3;
        listener->global(listener_data, upper.registry_.get(), 20, "wl_output", 1);
        if (!upper.output_ || upper.output_->id != 20) return 3;
        local::WaylandClient lower;
        if (!lower.bind_protocol() || lower.outputs_.size() != 1 || lower.outputs_[0]) return 3;
        listener->global(listener_data, lower.registry_.get(), 20, "wl_output", 1);
        if (lower.outputs_.size() != 2 || lower.outputs_[0] || !lower.outputs_[1] || lower.outputs_[1]->id != 20) return 3;
        std::printf("failed first output then successful second: upper=%u lower_count=%zu lower_index0_null=%d lower_index1=%u\n",
                    upper.output_->id, lower.outputs_.size(), !lower.outputs_[0], lower.outputs_[1]->id);
    }
    fail_output_id = 0;
    offer_output = true; offer_shm = true;
    for (bool held : {false, true}) {
        if (!run_close_lifetime<upstream::WaylandClient>("upstream", held) ||
            !run_close_lifetime<local::WaylandClient>("local", held)) return 4;
    }
    {
        upstream::WaylandClient client;
        if (!client.bind_protocol() || !client.output_ || client.output_->id != 1) return 1;
        auto existing_capture_output = client.output_; // Constructor's shared_ptr snapshot, modeled here.
        listener->global_remove(listener_data, client.registry_.get(), 1);
        listener->global(listener_data, client.registry_.get(), 20, "wl_output", 1);
        std::printf("upstream after remove/add: client=%u existing=%u\n", client.output_->id, existing_capture_output->id);
        if (client.output_->id != 20 || existing_capture_output->id != 1) return 1;
    }
    {
        local::WaylandClient client;
        if (!client.bind_protocol() || client.outputs_.size() != 1 || client.outputs_[0]->id != 1) return 1;
        auto existing_capture_output = client.outputs_[0]; // Constructor's shared_ptr snapshot, modeled here.
        listener->global_remove(listener_data, client.registry_.get(), 1);
        listener->global(listener_data, client.registry_.get(), 20, "wl_output", 1);
        if (client.outputs_.size() != 2) return 1;
        std::printf("local after remove/add: count=%zu index0=%u index1=%u existing=%u\n",
                    client.outputs_.size(), client.outputs_[0]->id, client.outputs_[1]->id, existing_capture_output->id);
        if (client.outputs_[0]->id != 1 || client.outputs_[1]->id != 20 || existing_capture_output->id != 1) return 1;
    }
    return 0;
}
