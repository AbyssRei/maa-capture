// Deterministic event injection, not a substitute for the private-daemon tests.
#include "maa-capture/Linux/PipeWireScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include "Linux/PipeWireRoute.hpp"
#include <pipewire/thread-loop.h>
#include <spa/param/video/format-utils.h>
#include <cstdio>
#include <stdexcept>
#include <unistd.h>
#include <dlfcn.h>
#include <cstdlib>
#include "maa-capture/Logger.h"

extern "C" void mws_test_pw_before_conversion(void (*)());
extern "C" unsigned mws_test_pw_pauses();
extern "C" unsigned mws_test_pw_formats();

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

// Faults are confined to this helper process, never the SDK or producer.
namespace {
enum class Fault { None, Connect, Disconnect };
thread_local Fault fault = Fault::None;
int cleanup_reports;
}
extern "C" int pw_stream_connect(pw_stream* stream, pw_direction direction, uint32_t target,
                                 pw_stream_flags flags, const spa_pod** params, uint32_t count) {
    if (fault == Fault::Connect) {
        fault = Fault::None;
        errno = EINVAL;
        return -EPIPE;
    }
    static auto real = reinterpret_cast<decltype(&pw_stream_connect)>(dlsym(RTLD_NEXT, "pw_stream_connect"));
    return real(stream, direction, target, flags, params, count);
}
extern "C" int pw_stream_disconnect(pw_stream* stream) {
    if (fault == Fault::Disconnect) {
        fault = Fault::None;
        errno = EINVAL;
        return -EIO;
    }
    static auto real = reinterpret_cast<decltype(&pw_stream_disconnect)>(dlsym(RTLD_NEXT, "pw_stream_disconnect"));
    return real(stream);
}

namespace mws {
struct ScreencapMgrTestAccess {
    static void attach(ScreencapMgr& manager, const std::shared_ptr<ScreencapBase>& unit) {
        manager.units_["PipeWire"] = unit;
    }
};

struct PipeWireTestAccess {
    using Backend = PipeWireScreencap;
    using Format = Backend::Format;
    static constexpr Format bgra {2, 2, SPA_VIDEO_FORMAT_BGRA};
    static constexpr Format rgba {2, 2, SPA_VIDEO_FORMAT_RGBA};

    static void exercise(Backend& unit) {
        // No thread runs: these calls are serialized like callbacks under the loop lock.
        unit.pw_thread_loop_ = pw_thread_loop_new("state-test", nullptr);
        CHECK(unit.pw_thread_loop_);
        unit.change_format(bgra);
        const auto original = unit.generation_;
        unit.change_format(bgra);
        CHECK(unit.generation_ == original);
        unit.wait_ = Backend::Wait::Waiting;
        unit.change_format({});
        CHECK(unit.wait_ == Backend::Wait::Invalidated);
        unit.change_format(bgra);
        CHECK(unit.generation_ != original && !unit.incoming_);
        unit.wait_ = Backend::Wait::Ready;
        unit.incoming_.emplace(Backend::RawFrame {Image(2, 2, 4), bgra, unit.generation_});
        unit.change_format(rgba);
        CHECK(!unit.incoming_ && unit.wait_ == Backend::Wait::Invalidated);
        unit.disconnect_stream();
        CHECK(unit.wait_locked(true) == Backend::Wait::Disconnected);
        unit.pw_on_stream_param_changed(&unit, SPA_PARAM_Format, nullptr);
        CHECK(!unit.connected() && !unit.format_.width);
    }

    static void notify(Backend& unit, const spa_video_info_raw& raw) {
        uint8_t bytes[1024];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes, sizeof bytes);
        const auto* pod = spa_format_video_raw_build(&builder, SPA_PARAM_Format, &raw);
        CHECK(pod);
        unit.pw_on_stream_param_changed(&unit, SPA_PARAM_Format, pod);
    }

    static void format_identity(Backend& unit) {
        spa_video_info_raw raw {};
        raw.format = SPA_VIDEO_FORMAT_BGRA;
        raw.size = {2, 2};
        raw.color_range = SPA_VIDEO_COLOR_RANGE_0_255;
        notify(unit, raw);
        auto first = unit.screencap();
        CHECK(first && unit.validate_pending_frame(*first));
        raw.framerate = {30, 1};
        notify(unit, raw);
        CHECK(unit.validate_pending_frame(*first)); // cadence is not pixel layout
        const auto change = [&] {
            const auto old = unit.generation_;
            notify(unit, raw);
            CHECK(unit.generation_ != old);
            const auto current = unit.generation_;
            notify(unit, raw);
            CHECK(unit.generation_ == current);
        };
        raw.color_range = SPA_VIDEO_COLOR_RANGE_16_235;
        change();
        raw.color_range = SPA_VIDEO_COLOR_RANGE_0_255;
        change();
        CHECK(!unit.validate_pending_frame(*first));
        raw.color_matrix = SPA_VIDEO_COLOR_MATRIX_BT709;
        change();
        raw.color_primaries = SPA_VIDEO_COLOR_PRIMARIES_BT709;
        change();
        raw.transfer_function = SPA_VIDEO_TRANSFER_BT709;
        change();
        raw.flags = SPA_VIDEO_FLAG_MODIFIER; // explicit linear vs absent
        change();
        raw.modifier = 1;
        change();
    }

    static void choice_identity(Backend& unit) {
        // Keep all other fields fixed so optional fields cannot silently disappear.
        const auto notify_choice = [&](uint32_t field, uint32_t choice, uint32_t range) {
            uint8_t bytes[1024];
            spa_pod_builder builder = SPA_POD_BUILDER_INIT(bytes, sizeof bytes);
            spa_pod_frame object, wrapper;
            spa_pod_builder_push_object(&builder, &object, SPA_TYPE_OBJECT_Format, SPA_PARAM_Format);
            spa_pod_builder_add(&builder, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
                                SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), 0);
            const auto property = [&](uint32_t key, auto write) {
                spa_pod_builder_prop(&builder, key, 0);
                if (field == key) spa_pod_builder_push_choice(&builder, &wrapper, choice, 0);
                write(false);
                if (field == key) {
                    if (choice == SPA_CHOICE_Enum) write(true);
                    spa_pod_builder_pop(&builder, &wrapper);
                }
            };
            property(SPA_FORMAT_VIDEO_format, [&](bool alt) {
                spa_pod_builder_id(&builder, alt ? SPA_VIDEO_FORMAT_RGBA : SPA_VIDEO_FORMAT_BGRA);
            });
            property(SPA_FORMAT_VIDEO_size, [&](bool alt) { spa_pod_builder_rectangle(&builder, alt ? 4 : 2, 2); });
            property(SPA_FORMAT_VIDEO_colorRange, [&](bool alt) {
                spa_pod_builder_id(&builder, alt ? uint32_t(SPA_VIDEO_COLOR_RANGE_16_235) : range);
            });
            property(SPA_FORMAT_VIDEO_modifier, [&](bool alt) { spa_pod_builder_long(&builder, alt ? 1 : 0); });
            auto* pod = static_cast<spa_pod*>(spa_pod_builder_pop(&builder, &object));
            CHECK(pod);
            unit.pw_on_stream_param_changed(&unit, SPA_PARAM_Format, pod);
        };
        constexpr auto full = SPA_VIDEO_COLOR_RANGE_0_255;
        notify_choice(SPA_FORMAT_VIDEO_colorRange, SPA_CHOICE_None, full);
        CHECK(unit.format_.range == full && (unit.format_.flags & SPA_VIDEO_FLAG_MODIFIER));
        const auto fixed = unit.format_;
        for (auto field : {SPA_FORMAT_VIDEO_format, SPA_FORMAT_VIDEO_size,
                           SPA_FORMAT_VIDEO_colorRange, SPA_FORMAT_VIDEO_modifier}) {
            const auto generation = unit.generation_;
            notify_choice(field, SPA_CHOICE_None, full);
            CHECK(unit.generation_ == generation && unit.format_ == fixed);
            auto frame = unit.screencap();
            CHECK(frame && unit.validate_pending_frame(*frame));
            notify_choice(field, SPA_CHOICE_Enum, full);
            CHECK(!unit.format_.width && !unit.validate_pending_frame(*frame));
            notify_choice(field, SPA_CHOICE_None, full);
            CHECK(unit.format_ == fixed && !unit.validate_pending_frame(*frame));
            auto next = unit.screencap();
            CHECK(next && unit.validate_pending_frame(*next));
        }
        notify_choice(SPA_FORMAT_VIDEO_colorRange, SPA_CHOICE_None, SPA_VIDEO_COLOR_RANGE_16_235);
        CHECK(unit.format_.range == SPA_VIDEO_COLOR_RANGE_16_235 && unit.format_ != fixed);
    }

    static void start(Backend& unit) {
        unit.pw_thread_loop_ = pw_thread_loop_new("commit-test", nullptr);
        CHECK(unit.pw_thread_loop_);
        unit.connected_ = true;
        unit.change_format(bgra);
        unit.route_ = std::make_unique<Backend::Route>(unit);
        auto& route = *unit.route_;
        route.cookie = 123;
        route.serial = (uint64_t(1) << 32) + 42;
        route.pin();
        route.enumerated = true;
        route.receiver = 21;
        route.link_id = 22;
        set_link(unit, PW_LINK_STATE_ACTIVE);
    }
    static void set_link(Backend& unit, pw_link_state state, uint32_t source = 11) {
        pw_link_info info {};
        info.id = 22;
        info.input_node_id = 21;
        info.output_node_id = source;
        info.state = state;
        unit.route_->observe(info);
    }
    static void publish(Backend& unit) {
        unit.published_generation_ = unit.generation_;
        unit.published_route_ = unit.route_epoch_;
    }
    static void early_link(Backend& unit, bool remove, uint32_t local) {
        auto& route = *unit.route_;
        route.unlink();
        route.receiver = PW_ID_ANY;
        static const pw_stream_events events { .version = PW_VERSION_STREAM_EVENTS };
        auto* stream = pw_stream_new_simple(pw_thread_loop_get_loop(unit.pw_thread_loop_), "unbound", nullptr, &events, nullptr);
        CHECK(stream && pw_stream_get_node_id(stream) == PW_ID_ANY);
        unit.pw_stream_ = stream;
        spa_dict_item items[] = {{PW_KEY_LINK_INPUT_NODE, "80"}, {PW_KEY_LINK_OUTPUT_NODE, "81"}};
        spa_dict props = SPA_DICT_INIT(items, 2);
        route.global(99, PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props);
        unit.pw_stream_ = nullptr;
        pw_stream_destroy(stream);
        CHECK(!unit.terminal_ && !unit.route_verified());
        CHECK(route.pending.size() == 1);
        if (remove) route.removed(99);
        route.identify(local);
        CHECK(route.pending.empty() && !unit.route_verified());
        if (local == 80 && !remove) {
            CHECK(unit.terminal_ && unit.route_error_ == MAA_WS_SOURCE_MISMATCH);
        } else {
            CHECK(!unit.terminal_ && route.receiver == local);
        }
    }
    static void route_evidence(Backend& unit) {
        auto& route = *unit.route_;
        CHECK(unit.route_verified());
        route.enumerated = false;
        CHECK(!unit.route_verified());
        route.enumerated = true;
        CHECK(!route.accept_input(11)); // additional link on the same input
        CHECK(unit.terminal_ && unit.route_error_ == MAA_WS_SOURCE_MISMATCH);
        CHECK(!unit.route_verified());
        CHECK(!Backend::Route::number<uint64_t>(nullptr, PW_KEY_OBJECT_SERIAL));
        for (auto text : {"", "-1", "42x", "4294967295", "18446744073709551616"}) {
            spa_dict_item item {PW_KEY_OBJECT_SERIAL, text};
            spa_dict props = SPA_DICT_INIT(&item, 1);
            CHECK(!Backend::Route::number<uint64_t>(&props, PW_KEY_OBJECT_SERIAL));
        }
    }
    static void identity(Backend& unit, bool restart) {
        const auto pin = unit.pinned_;
        unit.close();
        CHECK(pin && unit.pinned_ == pin);
        start(unit);
        if (restart) unit.route_->cookie = 124;
        else unit.route_->serial = 42; // same low 32 bits
        unit.route_->pin();
        CHECK(unit.lost_ && unit.terminal_ && unit.pinned_ == pin);
        unit.close();
        CHECK(!unit.init() && unit.last_error().code == MAA_WS_TARGET_CHANGED);
    }
    static void conversion_format(Backend& unit) {
        static thread_local Backend* receiver;
        receiver = &unit;
        OnScopeLeave([] { mws_test_pw_before_conversion(nullptr); receiver = nullptr; });
        mws_test_pw_before_conversion([] {
            auto& stream = *receiver;
            pw_thread_loop_lock(stream.pw_thread_loop_);
            OnScopeLeave([&] { pw_thread_loop_unlock(stream.pw_thread_loop_); });
            CHECK(stream.route_verified());
            const auto epoch = stream.route_epoch_;
            const auto generation = stream.generation_;
            const auto original = stream.format_;
            auto changed = original;
            changed.range = SPA_VIDEO_COLOR_RANGE_16_235;
            stream.change_format(changed);
            stream.change_format(original);
            CHECK(stream.route_verified() && stream.route_epoch_ == epoch && stream.generation_ == generation + 2);
        });
        CHECK(!unit.capture_image() && unit.last_error().code == MAA_WS_LAYOUT_CHANGED);
        CHECK(!mws_test_pw_pauses() && !unit.published_generation_);
    }
    static void wait_for_rgba(Backend& unit) {
        // A Format(null) event or transient PAUSED is not an idle, usable stream.
        for (int i = 0; i < 400; ++i) {
            pw_thread_loop_lock(unit.pw_thread_loop_);
            const bool ready = unit.route_verified() && unit.format_.pixel == SPA_VIDEO_FORMAT_RGBA &&
                               pw_stream_get_state(unit.pw_stream_, nullptr) == PW_STREAM_STATE_STREAMING;
            pw_thread_loop_unlock(unit.pw_thread_loop_);
            if (ready) return;
            usleep(5000);
        }
        throw std::runtime_error("RGBA route did not return to streaming");
    }
    static void expire(Backend& unit) { unit.change_format(rgba); unit.change_format(bgra); }
};

// Trigger a real producer renegotiation after the native conversion has
// committed, before the direct C++ publisher can return its frame.
struct LateFormat : PipeWireScreencap {
    using PipeWireScreencap::PipeWireScreencap;
    bool switched = false;
    std::optional<Image> capture_image() override {
        auto image = PipeWireScreencap::capture_image();
        if (switched) return image;
        switched = true;
        CHECK(image);
        switch_format(*this);
        return image;
    }
    static void switch_format(PipeWireScreencap& unit) {
        const auto before = mws_test_pw_formats();
        auto* command = std::fopen("switch", "w");
        CHECK(command && !std::fclose(command));
        for (int i = 0; i < 400 && mws_test_pw_formats() == before; ++i) usleep(5000);
        CHECK(mws_test_pw_formats() != before);
        PipeWireTestAccess::wait_for_rgba(unit);
    }
};

struct LateCommit : PipeWireScreencap {
    using PipeWireScreencap::PipeWireScreencap;
    bool armed = false;
    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        ScreencapBase::set_operation(operation);
        if (!operation && armed) {
            armed = false;
            LateFormat::switch_format(*this);
        }
    }
};

struct Fixture : PipeWireScreencap {
    Fixture() : PipeWireScreencap(CaptureTarget::pipewire(-1, 11), true) { PipeWireTestAccess::start(*this); }
    bool expire_on_copy = false, expire_on_unbind = false, timeout = false;
    std::optional<Image> capture_image() override {
        if (timeout) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "injected silence", method_);
            return {};
        }
        // Like capture_image() in the native backend, recreate a released session.
        if (!connected()) PipeWireTestAccess::start(*this);
        PipeWireTestAccess::publish(*this);
        Image image(2, 2, 3);
        std::memset(image.data, 42, 12);
        if (expire_on_copy) PipeWireTestAccess::expire(*this);
        return image;
    }
    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        if (!operation && expire_on_unbind) PipeWireTestAccess::expire(*this);
        ScreencapBase::set_operation(std::move(operation));
    }
};
struct CaptureCancellationTestAccess {
    static void arm(CaptureCancellation& signal) { signal.state_.store(2); }
};

// Trigger only at the final check of the candidate being handed to the caller,
// never during validation of the original cached NEW sample.
struct LatePolicy : Fixture {
    uint32_t fault = 0;
    bool fired = false;
    bool validate_pending_frame(const CaptureFrame& frame) override {
        if (!Fixture::validate_pending_frame(frame)) return false;
        if (fault && !fired && (!timeout || frame.sample.flags == MAA_WS_SAMPLE_REUSED)) {
            fired = true;
            if (fault == MAA_WS_CANCELLED) CHECK(operation_->cancellation->request());
            else if (fault == MAA_WS_DEADLINE_EXCEEDED) operation_->deadline_ns = 0;
            else {
                while (capture_clock_ns() - frame.sample.sampled_at_ns <= operation_->max_sample_age_ns) usleep(500);
            }
        }
        return true;
    }
};

static void direct_policy() {
    unsigned failures = 0;
    for (bool replay : {false, true}) {
        for (auto fault : {MAA_WS_CANCELLED, MAA_WS_DEADLINE_EXCEEDED, MAA_WS_STALE_FRAME}) {
            LatePolicy unit;
            auto operation = std::make_shared<CaptureOperation>();
            operation->epoch = 2;
            operation->cancellation = std::make_shared<CaptureCancellation>();
            CaptureCancellationTestAccess::arm(*operation->cancellation);
            if (fault == MAA_WS_STALE_FRAME) operation->max_sample_age_ns = 50'000'000;
            unit.set_operation(operation);
            if (replay) CHECK(unit.screencap());
            unit.timeout = replay;
            unit.fault = fault;
            auto frame = unit.screencap();
            std::fprintf(stderr, "late policy replay=%d fault=%u fired=%d returned=%d error=%u\n",
                         int(replay), fault, int(unit.fired), int(bool(frame)), unit.last_error().code);
            if (!unit.fired || frame || unit.last_error().code != fault) ++failures;
        }
    }
    CHECK(failures == 0);
    Fixture samples;
    const auto old = samples.screencap();
    PipeWireTestAccess::expire(samples);
    const auto current = samples.screencap();
    CHECK(old && current && !samples.validate_pending_frame(*old));
    CHECK(samples.validate_pending_frame(*current));
    samples.timeout = true;
    const auto replay = samples.screencap();
    CHECK(replay && replay->sample.sample_id == current->sample.sample_id && replay->sample.flags == MAA_WS_SAMPLE_REUSED);
}

struct LateInterruption : Fixture {
    std::shared_ptr<CaptureOperation> bound;
    bool armed = false, cancel = false;
    int stops = 0;
    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        if (operation) bound = operation;
        Fixture::set_operation(std::move(operation));
    }
    bool validate_pending_frame(const CaptureFrame& frame) override {
        if (armed && !operation_) {
            if (cancel) CHECK(bound->cancellation->request());
            else bound->deadline_ns = 0; // expire only after unbinding, without a timing race
        }
        return Fixture::validate_pending_frame(frame);
    }
    void inactive() override { ++stops; }
};

static void test_interruption(bool cancel) {
    auto unit = std::make_shared<LateInterruption>();
    ScreencapMgr manager({CaptureTarget::pipewire(-1, 11), Method_PipeWire});
    ScreencapMgrTestAccess::attach(manager, unit);
    CHECK(manager.connect());
    unit->cancel = cancel;
    unit->armed = true;
    CHECK(!manager.screencap());
    CHECK(manager.last_error().code == (cancel ? MAA_WS_CANCELLED : MAA_WS_DEADLINE_EXCEEDED));
    CHECK(!manager.connected() && unit->stops == 1);
    CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_INVALID_STATE);
    unit->armed = false;
    CHECK(manager.connect() && manager.screencap());
}
} // namespace mws

int main(int argc, char** argv) {
    using namespace mws;
    try {
        if (argc == 3 && !std::strcmp(argv[1], "cancel-disconnect-error")) {
            static std::shared_ptr<CaptureCancellation> cancel;
            g_log_sink = [](LogLevel, const std::string& message) {
                std::fprintf(stderr, "%s\n", message.c_str());
                if (message.find("event=manager_cleanup_failed") != std::string::npos &&
                    message.find("native=5 domain=errno primary_preserved=1") != std::string::npos) ++cleanup_reports;
            };
            ScreencapMgr manager({CaptureTarget::pipewire(-1, std::stoul(argv[2])), Method_PipeWire});
            cancel = manager.cancellation_handle();
            mws_test_pw_before_conversion([] {
                fault = Fault::Disconnect;
                CHECK(cancel->request());
            });
            CHECK(!manager.connect() && manager.last_error().code == MAA_WS_CANCELLED);
            CHECK(fault == Fault::None && cleanup_reports == 1 && !manager.connected());
            manager.inactive();
            CHECK(!manager.connect() && manager.last_error().code == MAA_WS_INVALID_STATE);
            CHECK(cleanup_reports == 1);
            return 0;
        }
        if (argc == 2 && !std::strcmp(argv[1], "direct-policy")) {
            direct_policy();
            return 0;
        }
        if (argc == 3 && (!std::strcmp(argv[1], "commit-idle-strict") || !std::strcmp(argv[1], "commit-idle-cache"))) {
            const auto target = CaptureTarget::pipewire(-1, std::stoul(argv[2]));
            ScreencapMgr manager({target, Method_PipeWire});
            auto unit = std::make_shared<LateCommit>(target, !std::strcmp(argv[1], "commit-idle-cache"));
            ScreencapMgrTestAccess::attach(manager, unit);
            CHECK(manager.connect());
            unit->armed = true;
            CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_LAYOUT_CHANGED);
            CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_TIMEOUT);
            return 0;
        }
        if (argc == 3 && (!std::strcmp(argv[1], "connect-publish-strict") || !std::strcmp(argv[1], "connect-publish-cache"))) {
            auto target = CaptureTarget::pipewire(-1, std::stoul(argv[2]));
            ScreencapMgr manager({target, Method_PipeWire});
            ScreencapMgrTestAccess::attach(manager, std::make_shared<LateFormat>(target, !std::strcmp(argv[1], "connect-publish-cache")));
            CHECK(!manager.connect());
            const auto& error = manager.last_error();
            std::fprintf(stderr, "connect publish error=%u stage=%u\n", error.code, error.stage);
            CHECK(error.code == MAA_WS_LAYOUT_CHANGED && error.stage == MAA_WS_STAGE_CONNECT);
            return 0;
        }
        if (argc == 3 && (!std::strcmp(argv[1], "publish-strict") || !std::strcmp(argv[1], "publish-cache"))) {
            LateFormat unit(CaptureTarget::pipewire(-1, std::stoul(argv[2])), !std::strcmp(argv[1], "publish-cache"));
            const auto frame = unit.screencap();
            std::fprintf(stderr, "late format: returned=%d error=%u\n", int(bool(frame)), unit.last_error().code);
            CHECK(!frame && unit.last_error().code == MAA_WS_LAYOUT_CHANGED);
            auto start = capture_clock_ns();
            CHECK(!unit.screencap());
            std::fprintf(stderr, "idle after late format: error=%u message=%s\n", unit.last_error().code, unit.last_error().message);
            CHECK(capture_clock_ns() - start >= 2'500'000'000ULL);
            CHECK(unit.last_error().code == MAA_WS_TIMEOUT);
            auto* command = std::fopen("feed", "w");
            CHECK(command && !std::fclose(command));
            auto fresh = unit.screencap();
            CHECK(fresh && fresh->sample.flags == MAA_WS_SAMPLE_NEW);
            return 0;
        }
        if (argc == 3 && !std::strcmp(argv[1], "conversion-format")) {
            PipeWireScreencap unit(CaptureTarget::pipewire(-1, std::stoul(argv[2])));
            PipeWireTestAccess::conversion_format(unit);
            return 0;
        }
        if (argc == 3 && (!std::strcmp(argv[1], "connect-error") || !std::strcmp(argv[1], "rollback-error"))) {
            const bool rollback = !std::strcmp(argv[1], "rollback-error");
            fault = rollback ? Fault::Disconnect : Fault::Connect;
            g_log_sink = [](LogLevel, const std::string& message) {
                std::fprintf(stderr, "%s\n", message.c_str());
                if (message.find("event=manager_cleanup_failed") != std::string::npos &&
                    message.find("native=5 domain=errno primary_preserved=1") != std::string::npos) ++cleanup_reports;
            };
            ScreencapMgr manager({CaptureTarget::pipewire(-1, std::stoul(argv[2])), Method_PipeWire});
            CHECK(!manager.connect() && fault == Fault::None);
            const auto error = manager.last_error();
            CHECK(error.stage == MAA_WS_STAGE_CONNECT && error.method == MAA_WS_METHOD_PIPEWIRE);
            if (rollback) {
                CHECK(error.code == MAA_WS_SOURCE_MISMATCH && !error.native_code);
                const auto clean = std::string(std::getenv("XDG_RUNTIME_DIR")) + "/clean-config";
                CHECK(!setenv("XDG_CONFIG_HOME", clean.c_str(), 1));
                CHECK(!manager.connect() && manager.last_error().code == MAA_WS_INVALID_STATE);
                CHECK(cleanup_reports == 1);
            } else {
                CHECK(error.code == MAA_WS_CAPTURE_FAILED && error.native_code == EPIPE);
                CHECK(!std::strcmp(error.native_domain, "errno") && std::strstr(error.message, "connect"));
                CHECK(!cleanup_reports && manager.connect() && manager.screencap());
            }
            return 0;
        }
        if (argc == 3 && !std::strcmp(argv[1], "conversion")) {
            PipeWireScreencap unit(CaptureTarget::pipewire(-1, std::stoul(argv[2])));
            mws_test_pw_before_conversion([] {
                auto* command = std::fopen("phase1", "w");
                CHECK(command && !std::fclose(command));
                for (int i = 0; i < 400 && !mws_test_pw_pauses(); ++i) usleep(5000);
                CHECK(mws_test_pw_pauses() == 1);
            });
            CHECK(!unit.capture_image());
            CHECK(mws_test_pw_pauses() == 1 && unit.last_error().code == MAA_WS_LAYOUT_CHANGED);
            return 0;
        }
        // The private protocol supervisor replaces the producer between these
        // captures. Keep the same backend (and pin), not the old connection.
        if (argc == 3 && !std::strcmp(argv[1], "reopen")) {
            PipeWireScreencap unit(CaptureTarget::pipewire(-1, std::stoul(argv[2])));
            CHECK(unit.screencap());
            unit.close();
            std::puts("receiver closed");
            std::fflush(stdout);
            CHECK(std::getchar() == 'R');
            CHECK(!unit.screencap());
            CHECK(unit.last_error().code == MAA_WS_TARGET_CHANGED);
            return 0;
        }
        if (argc == 2) {
            if (!std::strcmp(argv[1], "early_link")) {
                Fixture unrelated, removed, conflict;
                PipeWireTestAccess::early_link(unrelated, false, 21);
                PipeWireTestAccess::early_link(removed, true, 80);
                PipeWireTestAccess::early_link(conflict, false, 80);
            }
            else if (!std::strcmp(argv[1], "identity")) {
                Fixture replaced, restarted, stream, ambiguous;
                PipeWireTestAccess::route_evidence(ambiguous);
                PipeWireTestAccess::identity(replaced, false);
                PipeWireTestAccess::identity(restarted, true);
                auto frame = stream.screencap();
                CHECK(frame);
                PipeWireTestAccess::set_link(stream, PW_LINK_STATE_PAUSED);
                CHECK(!stream.validate_pending_frame(*frame));
                PipeWireTestAccess::set_link(stream, PW_LINK_STATE_ACTIVE);
                CHECK(!stream.validate_pending_frame(*frame));
                stream.timeout = true;
                CHECK(!stream.screencap());
                stream.timeout = false;
                auto next = stream.screencap();
                CHECK(next);
                PipeWireTestAccess::set_link(stream, PW_LINK_STATE_ACTIVE, 12);
                CHECK(!stream.validate_pending_frame(*next));
                CHECK(stream.last_error().code == MAA_WS_SOURCE_MISMATCH);
            }
            else if (!std::strcmp(argv[1], "cancel")) test_interruption(true);
            else if (!std::strcmp(argv[1], "deadline")) test_interruption(false);
            else if (!std::strcmp(argv[1], "format")) {
                Fixture stream;
                PipeWireTestAccess::format_identity(stream);
            } else if (!std::strcmp(argv[1], "choice")) {
                Fixture stream;
                PipeWireTestAccess::choice_identity(stream);
            } else return 2;
            return 0;
        }
        auto target = CaptureTarget::pipewire(-1, 11);
        PipeWireScreencap backend(target);
        PipeWireTestAccess::exercise(backend);
        Fixture fixture;
        fixture.expire_on_copy = true;
        CHECK(!fixture.screencap() && fixture.last_error().code == MAA_WS_LAYOUT_CHANGED);
        fixture.expire_on_copy = false;
        auto first = fixture.screencap();
        CHECK(first);
        first->image.data[0] = 0;
        fixture.timeout = true;
        for (int i = 0; i < 2; ++i) {
            auto replay = fixture.screencap();
            CHECK(replay && replay->image.data[0] == 42 && replay->sample.flags == MAA_WS_SAMPLE_REUSED);
            replay->image.data[0] = 0;
        }
        auto unit = std::make_shared<Fixture>();
        ScreencapMgr manager({target, Method_PipeWire});
        ScreencapMgrTestAccess::attach(manager, unit);
        unit->expire_on_unbind = true;
        CHECK(!manager.connect() && !manager.connected());
        CHECK(manager.last_error().code == MAA_WS_LAYOUT_CHANGED && manager.last_error().stage == MAA_WS_STAGE_CONNECT);
        unit->expire_on_unbind = false;
        CHECK(manager.connect());
        unit->expire_on_unbind = true;
        CHECK(!manager.screencap() && manager.last_error().code == MAA_WS_LAYOUT_CHANGED);
        unit->expire_on_unbind = false;
        auto recovered = manager.screencap();
        CHECK(recovered && recovered->source.frame_id == 1);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "PipeWire state check failed: %s\n", e.what());
        return 1;
    }
}
