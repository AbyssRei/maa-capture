#pragma once
#include "maa-capture/Linux/PipeWireScreencap.h"
#include <pipewire/pipewire.h>
#include <pipewire/link.h>
#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <map>
#include <set>

MWS_NS_BEGIN
// All route callbacks run under the same loop lock as the media callbacks.
// Only the pin outlives a Core. Never retain pointers into an event dictionary.
struct PipeWireScreencap::Route {
    PipeWireScreencap& owner;
    pw_registry* registry = nullptr;
    pw_link* link = nullptr;
    spa_hook registry_hook {}, link_hook {};
    std::optional<uint32_t> cookie;
    std::optional<uint64_t> serial;
    int seq = -1;
    bool enumerated = false, active = false, recovering = false;
    uint32_t link_id = PW_ID_ANY, receiver = PW_ID_ANY;
    struct Candidate {
        uint32_t input, version;
        std::optional<uint32_t> output;
    };
    std::map<uint32_t, Candidate> pending;
    std::set<uint32_t> unresolved;
    unsigned registered_buffers = 0;
    bool budget_exhausted = false, core_disconnected = false, properties_failed = false;
    bool connect_failed = false;
    int native_error = 0;
    char link_error[sizeof(MaaWSError::message)] {};

    explicit Route(PipeWireScreencap& unit) : owner(unit) {}
    ~Route() {
        unlink();
        if (registry) {
            spa_hook_remove(&registry_hook);
            pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
        }
    }

    template<class T> static std::optional<T> number(const spa_dict* props, const char* key) {
        const char* text = props ? spa_dict_lookup(props, key) : nullptr;
        if (!text) return {};
        const char* end = text + std::strlen(text);
        T value {};
        auto parsed = std::from_chars(text, end, value);
        if (parsed.ec != std::errc() || parsed.ptr != end || uint32_t(value) == PW_ID_ANY) return {};
        return value;
    }

    void pin() {
        if (owner.terminal_ || !cookie) return;
        if (owner.pinned_ && owner.pinned_->cookie != *cookie)
            return owner.reject_route(MAA_WS_TARGET_CHANGED);
        if (!serial) return;
        Identity candidate {*cookie, *serial};
        if (owner.pinned_ && *owner.pinned_ != candidate) owner.reject_route(MAA_WS_TARGET_CHANGED);
        else owner.pinned_ = candidate; // even if negotiation or the first sample later fails
    }

    void unlink() {
        if (link) {
            spa_hook_remove(&link_hook);
            pw_proxy_destroy(reinterpret_cast<pw_proxy*>(link));
            link = nullptr;
        }
        link_id = PW_ID_ANY;
        active = false;
    }

    void save_link_error(const char* reason) noexcept {
        const std::string_view text = reason ? reason : "";
        if (text.empty() || !valid_utf8(text)) {
            std::strcpy(link_error, "PipeWire link failed");
            return;
        }
        if (text.size() < sizeof(link_error)) {
            std::memcpy(link_error, reason, text.size() + 1);
            return;
        }
        // Reserve the marker and NUL, then back up to a UTF-8 code point boundary.
        constexpr char marker[] = "...";
        size_t end = sizeof(link_error) - sizeof(marker);
        while (end && (static_cast<unsigned char>(reason[end]) & 0xc0) == 0x80) --end;
        std::memcpy(link_error, reason, end);
        std::memcpy(link_error + end, marker, sizeof(marker));
    }

    void observe(const pw_link_info& info) {
        if (owner.terminal_) return;
        if (info.id != link_id || info.input_node_id != receiver || info.output_node_id != owner.pipewire_node_id_) {
            owner.reject_route(MAA_WS_SOURCE_MISMATCH);
            return;
        }
        if (info.state == PW_LINK_STATE_ERROR) {
            // Link info owns the message only during the callback. Never throw
            // on a malformed diagnostic or retain a pointer into the event.
            active = false;
            save_link_error(info.error);
            owner.reject_route(MAA_WS_CAPTURE_FAILED);
            return;
        }
        const bool was_active = active;
        active = info.state == PW_LINK_STATE_ACTIVE;
        if (was_active && !active) owner.invalidate_route();
        if (!was_active && active) owner.resume_route();
        pw_thread_loop_signal(owner.pw_thread_loop_, false);
    }

    void global(uint32_t id, const char* type, uint32_t version, const spa_dict* props) {
        if (owner.terminal_) return;
        if (id == owner.pipewire_node_id_ && !std::strcmp(type, PW_TYPE_INTERFACE_Node)) {
            serial = number<uint64_t>(props, PW_KEY_OBJECT_SERIAL);
            if (!serial) owner.reject_route(MAA_WS_SOURCE_MISMATCH);
            else pin();
            return;
        }
        if (!owner.pw_stream_ || std::strcmp(type, PW_TYPE_INTERFACE_Link)) return;
        const auto input = number<uint32_t>(props, PW_KEY_LINK_INPUT_NODE);
        if (!input) {
            // Without an input ID this could be another client or a conflicting
            // path. Suspend delivery until all such globals have disappeared.
            const bool first = unresolved.empty();
            try { unresolved.insert(id); }
            catch (...) { return fail(ENOMEM); }
            if (first) {
                if (active) owner.invalidate_route();
                else recovering = true; // queued data can predate the first verified link
            }
            return;
        }
        const Candidate candidate {*input, version, number<uint32_t>(props, PW_KEY_LINK_OUTPUT_NODE)};
        const auto local = pw_stream_get_node_id(owner.pw_stream_);
        if (local == PW_ID_ANY && receiver == PW_ID_ANY) {
            // Registry notifications can precede the stream's bound node ID.
            // Copy only endpoint values, not the callback's borrowed dictionary.
            try { pending.insert_or_assign(id, candidate); }
            catch (...) { fail(ENOMEM); }
            return;
        }
        identify(local);
        if (!owner.terminal_) consider(id, candidate);
    }

    void identify(uint32_t local) {
        if (owner.terminal_ || (local == PW_ID_ANY && receiver == PW_ID_ANY)) return;
        if (receiver != PW_ID_ANY && receiver != local)
            return owner.reject_route(MAA_WS_SOURCE_MISMATCH);
        receiver = local;
        for (const auto& [id, candidate] : pending) {
            consider(id, candidate);
            if (owner.terminal_) break;
        }
        pending.clear();
    }

    void fail(int err) {
        if (!owner.route_error_) native_error = err;
        owner.reject_route(MAA_WS_SOURCE_MISMATCH);
    }

    void consider(uint32_t id, const Candidate& candidate) {
        if (candidate.input != receiver || !accept_input(candidate.output)) return;
        errno = 0;
        link = static_cast<pw_link*>(pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Link,
            std::min(candidate.version, uint32_t(PW_VERSION_LINK)), 0));
        if (!link) return fail(errno);
        link_id = id;
        static const pw_link_events events = {
            .version = PW_VERSION_LINK_EVENTS,
            .info = [](void* data, const pw_link_info* info) { static_cast<Route*>(data)->observe(*info); },
        };
        const int rc = pw_link_add_listener(link, &link_hook, &events, this);
        if (rc < 0) fail(-rc);
    }

    bool accept_input(std::optional<uint32_t> output) {
        // One video input. A second path is ambiguous even if one link matches.
        if (link_id == PW_ID_ANY && output == owner.pipewire_node_id_) return true;
        owner.reject_route(MAA_WS_SOURCE_MISMATCH);
        return false;
    }

    void removed(uint32_t id) {
        pending.erase(id);
        if (unresolved.erase(id) && unresolved.empty() && active && !owner.terminal_)
            owner.resume_route();
        if (id == owner.pipewire_node_id_ && serial) owner.reject_route(MAA_WS_TARGET_CHANGED);
        if (id == link_id) {
            // A pause already invalidated its route; a never-active link had
            // no verified samples to discard on the first real activation.
            const bool was_active = active;
            unlink();
            if (was_active && !owner.terminal_) owner.invalidate_route();
        }
    }
};

MWS_NS_END
