// Deterministic event injection, not a substitute for the private-daemon tests.
#include "maa-capture/Linux/PipeWireScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include <pipewire/thread-loop.h>
#include <spa/param/video/format-utils.h>
#include <cstdio>
#include <stdexcept>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (0)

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
    }
    static void publish(Backend& unit) { unit.published_generation_ = unit.generation_; }
    static void expire(Backend& unit) { unit.change_format(rgba); unit.change_format(bgra); }
};

struct Fixture : PipeWireScreencap {
    Fixture() : PipeWireScreencap(CaptureTarget::pipewire(-1, 11)) { PipeWireTestAccess::start(*this); }
    bool expire_on_copy = false, expire_on_unbind = false, timeout = false;
    std::optional<Image> capture_image() override {
        if (timeout) {
            error_ = capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE, "injected silence", method_);
            return {};
        }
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
        if (argc == 2) {
            if (!std::strcmp(argv[1], "cancel")) test_interruption(true);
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
