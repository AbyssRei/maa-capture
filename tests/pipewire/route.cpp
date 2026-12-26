// Queue substitutes are confined to this executable, not the protocol runner.
#include "Linux/PipeWireRoute.hpp"
#include "maa-capture/Logger.h"
#include <cstdio>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

namespace {
pw_buffer buffers[2] {};
int available, taken, returned, fail_at, flushes, queries, dequeues;
int returns[2] {};
bool fail_query;
int secondary_errors;
}

extern "C" int pw_stream_get_time_n(pw_stream*, pw_time* time, size_t) {
    ++queries;
    if (fail_query) {
        errno = EINVAL;
        return -EIO;
    }
    time->avail_buffers = available - taken;
    return 0;
}
extern "C" pw_buffer* pw_stream_dequeue_buffer(pw_stream*) {
    ++dequeues;
    return taken < available ? &buffers[taken++ % 2] : nullptr;
}
extern "C" int pw_stream_queue_buffer(pw_stream*, pw_buffer* buffer) {
    ++returns[buffer - buffers];
    if (++returned == fail_at) return -EIO;
    // The already-dequeued second buffer also fails: preserve the first cause.
    return fail_at && returned > fail_at ? -EPIPE : 0;
}
extern "C" int pw_stream_flush(pw_stream*, bool) {
    ++flushes;
    return 0;
}

namespace mws {
struct PipeWireTestAccess {
    using Backend = PipeWireScreencap;
    static void run(std::string_view scenario, std::string reason = {}, std::string_view expected = {}) {
        Backend unit(CaptureTarget::pipewire(-1, 41));
        unit.pw_thread_loop_ = pw_thread_loop_new("route-test", nullptr);
        CHECK(unit.pw_thread_loop_);
        unit.route_ = std::make_unique<Backend::Route>(unit);
        auto& route = *unit.route_;
        route.cookie = 1;
        route.serial = 42;
        route.pin();
        route.enumerated = true;
        route.receiver = 44;
        route.link_id = 46;
        unit.connected_ = true;
        unit.change_format({2, 2, SPA_VIDEO_FORMAT_BGRA});
        unit.pw_stream_ = reinterpret_cast<pw_stream*>(&unit); // opaque to queue substitutes
        OnScopeLeave([&] { unit.pw_stream_ = nullptr; });
        pw_link_info info {};
        info.id = 46;
        info.input_node_id = 44;
        info.output_node_id = 41;
        auto notify = [&](pw_link_state state) {
            info.state = state;
            route.observe(info);
        };
        uint8_t pixels[16] {};
        spa_chunk chunk {};
        chunk.size = sizeof(pixels);
        chunk.stride = 8;
        spa_data data {};
        data.type = SPA_DATA_MemPtr;
        data.data = pixels;
        data.chunk = &chunk;
        data.maxsize = sizeof(pixels);
        spa_buffer raw {};
        raw.n_datas = 1;
        raw.datas = &data;
        for (auto& buffer : buffers) {
            buffer.buffer = &raw;
            unit.tag_buffer(&unit, &buffer);
        }
        if (scenario == "first") {
            notify(PW_LINK_STATE_NEGOTIATING);
            route.removed(46);
            route.link_id = info.id = 47;
            available = 1;
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(!flushes && !taken && unit.route_verified());
            unit.wait_ = Backend::Wait::Waiting;
            unit.pw_on_stream_process(&unit);
            CHECK(unit.wait_ == Backend::Wait::Ready && unit.incoming_ && returns[0] == 1);
            return;
        }
        notify(PW_LINK_STATE_ACTIVE);
        unit.wait_ = Backend::Wait::Waiting;
        if (scenario == "pause_return" || scenario == "resume_return") {
            fail_at = 1;
            available = scenario == "pause_return" ? 1 : 0;
            notify(PW_LINK_STATE_PAUSED);
            CHECK(unit.terminal_ == (available == 1));
            available = 1;
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(flushes == 1 && taken == 1 && returned == 1 && returns[0] == 1);
            CHECK(unit.terminal_ && !unit.route_verified() && !unit.incoming_);
            CHECK(unit.source_error(MAA_WS_STAGE_CAPTURE));
            CHECK(unit.last_error().code == MAA_WS_CAPTURE_FAILED && unit.last_error().native_code == EIO);
            CHECK(!std::strcmp(unit.last_error().native_domain, "errno"));
            return;
        }
        if (scenario == "empty_pool") {
            // Link removal can unregister the entire pool before PAUSED.
            route.registered_buffers = 0;
            fail_query = true; // PipeWire 1.6.2 rejects time queries while paused.
            const auto epoch = unit.route_epoch_;
            notify(PW_LINK_STATE_PAUSED);
            CHECK(flushes == 1 && queries == 0 && dequeues == 0);
            CHECK(!unit.terminal_ && !unit.route_verified() && unit.route_epoch_ != epoch);
            CHECK(unit.wait_ == Backend::Wait::Invalidated);
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(unit.route_verified() && flushes == 1 && queries == 0 && dequeues == 0);
            return;
        }
        if (scenario == "query_failure") {
            notify(PW_LINK_STATE_PAUSED);
            available = 2;
            fail_query = true;
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(queries == 1);
            CHECK(taken == 2 && returned == 2 && !unit.route_verified() && unit.terminal_);
            CHECK(unit.source_error(MAA_WS_STAGE_CAPTURE));
            CHECK(unit.last_error().code == MAA_WS_CAPTURE_FAILED && unit.last_error().native_code == EIO);
            CHECK(!std::strcmp(unit.last_error().native_domain, "errno") && !route.budget_exhausted);
            return;
        }
        if (scenario == "budget") {
            available = 2;
            notify(PW_LINK_STATE_PAUSED);
            CHECK(taken == 2 && returned == 2 && !unit.terminal_);
            available += 3; // Two registered buffers plus one concurrent refill.
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(taken == 4 && returned == 4 && unit.terminal_ && !unit.route_verified());
            CHECK(unit.source_error(MAA_WS_STAGE_CAPTURE));
            CHECK(unit.last_error().code == MAA_WS_CAPTURE_FAILED && !unit.last_error().native_code);
            CHECK(std::strstr(unit.last_error().message, "budget"));
            return;
        }
        if (scenario == "unknown") {
            const auto epoch = unit.route_epoch_;
            route.global(91, PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, nullptr);
            route.global(92, PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, nullptr);
            CHECK(!unit.terminal_ && !unit.route_verified() && unit.route_epoch_ != epoch);
            CHECK(unit.wait_ == Backend::Wait::Invalidated && flushes == 1);
            route.removed(91);
            CHECK(!unit.route_verified());
            route.removed(92);
            CHECK(unit.route_verified() && unit.route_epoch_ != epoch);
            // An unknown link can also predate the first activation. Its queued
            // data must not become eligible when the last unknown link vanishes.
            route.active = false;
            route.global(93, PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, nullptr);
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(!unit.route_verified());
            available = 1;
            route.removed(93);
            CHECK(unit.route_verified() && taken == 1 && returned == 1);
            return;
        }
        if (scenario == "error_text") {
            info.error = reason.c_str();
            notify(PW_LINK_STATE_ERROR);
            reason.assign(reason.size(), 'X'); // borrowed storage is no longer valid
            CHECK(unit.terminal_ && unit.source_error(MAA_WS_STAGE_CAPTURE));
            const auto error = unit.last_error();
            CHECK(error.code == MAA_WS_CAPTURE_FAILED && !error.native_code);
            CHECK(valid_text(error.message) && expected == error.message);
            return;
        }
        if (scenario == "error") {
            char reason[] = "injected negotiation failure";
            info.error = reason;
            notify(PW_LINK_STATE_ERROR);
            reason[0] = 'X'; // callback data is borrowed
            CHECK(unit.terminal_ && !flushes && unit.wait_ != Backend::Wait::Waiting);
            notify(PW_LINK_STATE_ACTIVE);
            CHECK(!unit.route_verified() && unit.source_error(MAA_WS_STAGE_CAPTURE));
            CHECK(unit.last_error().code == MAA_WS_CAPTURE_FAILED);
            CHECK(std::strstr(unit.last_error().message, "injected negotiation failure"));
            return;
        }
        if (scenario == "paused") notify(PW_LINK_STATE_PAUSED);
        else CHECK(scenario == "intermediate" || scenario == "last");
        g_log_sink = [](LogLevel, const std::string& message) {
            if (message.find("event=pipewire_buffer_return_failed") != std::string::npos &&
                message.find("native=" + std::to_string(EPIPE)) != std::string::npos) ++secondary_errors;
        };
        available = scenario == "intermediate" ? 2 : 1;
        fail_at = 1;
        unit.pw_on_stream_process(&unit);
        notify(PW_LINK_STATE_ACTIVE);
        CHECK(returns[0] == 1 && returns[1] == available - 1);
        CHECK(secondary_errors == (scenario == "intermediate" ? 1 : 0));
        CHECK(unit.terminal_ && !unit.route_verified() && !unit.incoming_);
        CHECK(unit.wait_ != Backend::Wait::Ready && unit.wait_ != Backend::Wait::Waiting);
        CHECK(unit.source_error(MAA_WS_STAGE_CAPTURE));
        CHECK(unit.last_error().code == MAA_WS_CAPTURE_FAILED && unit.last_error().native_code == EIO);
        CHECK(!std::strcmp(unit.last_error().native_domain, "errno"));
    }
};
} // namespace mws

int main(int argc, char** argv) {
    try {
        CHECK(argc == 2);
        if (std::string_view(argv[1]) == "error_text") {
            constexpr size_t max = sizeof(MaaWSError::message) - 1;
            const std::string full(max, 'a');
            const std::string prefix(max - 3, 'a');
            const auto check = [](const std::string& message, std::string_view expected) {
                mws::PipeWireTestAccess::run("error_text", message, expected);
            };
            check(full, full);
            check(full + "b", prefix + "...");
            check(prefix + "源", prefix + "源");
            check(prefix + "源错误", prefix + "...");
            check(prefix.substr(1) + "源错误", prefix.substr(1) + "...");
            check(prefix.substr(2) + "源错误", prefix.substr(2) + "...");
            check(std::string(4096, 'a'), prefix + "...");
            check("", "PipeWire link failed");
            check("bad\xff", "PipeWire link failed");
            check(full + "more\xff", "PipeWire link failed");
        } else {
            mws::PipeWireTestAccess::run(argv[1]);
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Route check failed: %s\n", e.what());
        return 1;
    }
}
