// Pure synthetic checks: only ABI declarations; no Windows SDK, UI or capture calls.
#include "desktop_observation.hpp"
#include <cstdio>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    using namespace observation;
    const char* args[] = {"observer", "--auto", "--confirm-dedicated-desktop"};
    CHECK(!authorized(1, args) && !authorized(2, args) && authorized(3, args));
    args[1] = "--soak";
    CHECK(authorized(3, args));
    args[2] = "--confirm";
    CHECK(!authorized(3, args));
    args[1] = "--other";
    args[2] = "--confirm-dedicated-desktop";
    CHECK(!authorized(3, args));
    for (const auto mode : {"--desktop-on", "--desktop-off"}) {
        args[1] = mode;
        CHECK(!authorized(2,args) && authorized(3,args));
        args[2] = "--confirm";
        CHECK(!authorized(3,args));
        args[2] = "--confirm-dedicated-desktop";
    }
    CHECK(expected_framepool(Mode::desktop_on) == true && expected_framepool(Mode::desktop_off) == false);
    CHECK(!expected_framepool(Mode::automatic));
    const Counts zero{100, 0};
    const auto settled = resources({zero, zero, zero, zero, zero});
    const auto growth = resources({zero, zero, {100, 5}, zero, zero});
    const auto restore = focus({true, false, true, true, false});
    std::printf("zero=%d growth=%d restore=%d\n", exit_code(settled), exit_code(growth), exit_code(restore));
    CHECK(settled == verified && growth == failed && restore == failed);
    const Counts baseline{100, 10}, warm{130, 20};
    CHECK(resources({baseline, warm, {146, 24}, {100, 10}, {100, 10}}) == verified);
    CHECK(resources({baseline, warm, {147, 20}, baseline, baseline}) == failed);
    CHECK(resources({baseline, warm, {130, 25}, baseline, baseline}) == failed);
    CHECK(resources({baseline, warm, warm, {101, 10}, baseline}) == inconclusive);
    CHECK(resources({baseline, warm, warm, baseline, {100, 11}}) == inconclusive);
    CHECK(resources({baseline, {}, warm, baseline, baseline}) == inconclusive);
    CHECK(resources({baseline, warm, warm, {}, baseline}) == inconclusive);
    CHECK(focus({true, false, false, true, true}) == verified);
    CHECK(focus({true, true, false, true, true}) == failed); // transient activation, even if restored
    CHECK(focus({false, true, false, true, true}) == verified);
    CHECK(focus({true, true, true, true, true}) == inconclusive); // external input
    CHECK(focus({true, false, false, false, true}) == inconclusive); // missing control
    CHECK(focus({false, false, false, true, false}) == failed); // state not restored
    CHECK(combine(inconclusive,failed) == failed && combine(failed,inconclusive) == failed && combine(verified,inconclusive) == inconclusive);
    CHECK(exit_code(verified) == 0 && exit_code(failed) == 1 && exit_code(inconclusive) == 77);
    CHECK(focus({false,false,false,true,false,false}) == inconclusive);
    CHECK(resources({zero, zero, {100,0,false}, zero, zero}) == inconclusive);
    CHECK(release_phase(true,false) == "trial_rollback");
    CHECK(release_phase(false,false) == "select_rollback");
    CHECK(release_phase(false,true) == "release");
    CHECK(frame_geometry(-500,40,320,240,{-500,40,-180,280}));
    CHECK(!frame_geometry(-501,40,320,240,{-500,40,-180,280}));
    CHECK(!frame_geometry(-500,40,319,240,{-500,40,-180,280}));
    CHECK(!frame_geometry(-500,40,320,240,{-500,40,-180,279}));
    CHECK(style_known(0,0) && !style_known(0,5));
    CHECK(occlusion(false,true,false) == inconclusive && occlusion(true,true,false) == failed);
    CHECK(occlusion(false,false,true) == failed && occlusion(true,true,true) == verified);
    const Sample first{1,10,3,100};
    CHECK(advanced(first,{2,11,3,101},true));
    CHECK(!advanced(first,{1,11,3,101},true));
    CHECK(!advanced(first,{2,10,3,101},true));
    CHECK(!advanced(first,{2,11,4,101},true));
    CHECK(!advanced(first,{2,11,3,100},true));
    CHECK(!advanced(first,{2,11,3,101},false));
    ForegroundTransitions poll;
    CHECK(poll.change(1) && !poll.change(1) && poll.change(0) && poll.change(1));
    CHECK(parse_mode("--close") == Mode::close && parse_mode("--auto") == Mode::automatic);
    Box result{};
    const Box primary{0,0,1920,1080};
    CHECK(straddle(primary, {-2560,0,0,1440}, result) && result.left == -160 && result.right == 160);
    CHECK(straddle({0,-1080,1920,0}, primary, result) && result.top == -120);
    CHECK(!straddle(primary, {1921,0,3840,1080}, result));
    CHECK(!straddle(primary, {1920,900,3840,1980}, result));
    CHECK(!straddle(primary, primary, result));
    const auto s = summary({9, 1, 5, 8, 2});
    CHECK(s.median == 5 && s.p95 == 9 && s.maximum == 9);
    CHECK(summary({42}).p95 == 42 && summary({}).maximum == 0);

    const Delivery initial{{1,10,3,100},150};
    const Delivery queued{{1,11,3,101},151};
    const Delivery updated{{2,12,3,102},152};
    CHECK(legal_delivery(initial,150,151)); // Pending samples may predate the capture call.
    CHECK(legal_delivery({{1,10,3,100},100},99,101));
    CHECK(!legal_delivery(initial,151,152) && !legal_delivery(initial,140,149));
    CHECK(!legal_delivery({{1,10,3,100},0}) && !legal_delivery({{1,10,3,100},99}));
    CHECK(!legal_delivery({{1,0,3,100},150}) && !legal_delivery({{1,10,0,100},150}));
    CHECK(!legal_delivery({{1,10,3,0},150}));
    CHECK(!advances_delivery(initial,{{2,11,3,101},149}) && !advances_delivery(initial,{{2,11,3,101},150}));
    CHECK(advances_delivery(initial,{{1,10,3,100},151})); // Replay advances delivery, not native sampling.
    CHECK(!advances_sample(initial,{{1,10,3,100},151},false));
    constexpr auto pending = MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING;
    const Delivery reconnected{{2,12,3,130},150}; // ScreenDC need not change session IDs.
    CHECK(connection_sample(reconnected,2,pending,120,140));
    CHECK(legal_delivery(initial,145,155) && !connection_sample(initial,2,pending,120,140)); // Old pending sample, freshly delivered.
    CHECK(!connection_sample({{2,10,3,100},150},2,pending,120,140)); // New fixture color but old sample time.
    CHECK(!connection_sample({{1,12,3,130},150},2,pending,120,140)); // Current sample time but old fixture color.
    CHECK(!connection_sample({{2,12,3,145},150},2,pending,120,140)); // Later resampling is not connection evidence.
    CHECK(!connection_sample(reconnected,2,MAA_WS_SAMPLE_NEW,120,140));
    const StreamSample stream_start{initial,800,1}, unseen_replay{queued,801,1};
    const StreamSample same_replay{{{1,10,3,100},151},800,1};
    CHECK(stream_progress(stream_start,unseen_replay,true));
    CHECK(stream_progress(stream_start,same_replay,true));
    CHECK(!stream_progress(stream_start,same_replay,false));
    CHECK(!stream_progress(stream_start,{same_replay.delivery,801,1},true));
    CHECK(!stream_progress(stream_start,{same_replay.delivery,800,0},true));
    CHECK(!stream_progress(stream_start,{{{1,10,3,101},151},800,1},true));
    CHECK(!stream_progress(stream_start,{{{2,10,3,100},151},800,1},true));
    CHECK(!stream_progress(unseen_replay,{{{1,10,3,100},152},800,1},true));

    MarkerObservation late{initial};
    CHECK(late.observe(queued,true,verified) == inconclusive && late.pending());
    CHECK(late.observe(updated,true,verified) == verified && !late.pending() && late.attempts == 2);
    MarkerObservation static_marker{initial};
    for (unsigned i=0; i<marker_attempts; ++i) {
        CHECK(static_marker.pending());
        CHECK(static_marker.observe({{1,11+i,3,101+i},151+i},true,verified) == inconclusive);
    }
    CHECK(!static_marker.pending() && static_marker.attempts == marker_attempts);
    CHECK(static_marker.observe({{2,20,3,120},170},true,verified) == inconclusive);
    MarkerObservation hidden_regression{initial};
    CHECK(hidden_regression.observe(queued,true,verified) == inconclusive);
    CHECK(hidden_regression.observe({{2,12,3,102},151},true,verified) == failed && !hidden_regression.pending());
    CHECK(hidden_regression.observe(updated,true,verified) == failed);
    for (auto invalid : {Delivery{{2,11,4,101},151}, Delivery{{2,11,3,100},151},
                         Delivery{{2,10,3,101},151}, Delivery{{0,11,3,101},151}}) {
        MarkerObservation bad{initial};
        CHECK(bad.observe(invalid,true,verified) == failed && !bad.pending());
    }
    MarkerObservation wrong_flag{initial}, wrong_source{initial}, missing_control{initial};
    CHECK(wrong_flag.observe(queued,false,verified) == failed && !wrong_flag.pending());
    CHECK(wrong_source.observe(queued,true,failed) == failed && !wrong_source.pending());
    CHECK(missing_control.observe(updated,true,inconclusive) == inconclusive && !missing_control.pending());
    CHECK(missing_control.observe(updated,true,verified) == inconclusive);

    CHECK(position(std::nullopt,primary) == Geometry::unavailable);
    CHECK(position(primary,primary) == Geometry::matched);
    CHECK(position(Box{1,0,1920,1080},primary) == Geometry::changed);
    CHECK(occlusion(false,Geometry::unavailable,verified,failed) == inconclusive);
    CHECK(occlusion(true,Geometry::unavailable,inconclusive,failed) == inconclusive);
    CHECK(occlusion(false,Geometry::matched,verified,failed) == inconclusive);
    CHECK(occlusion(false,Geometry::changed,verified,inconclusive) == failed);
    CHECK(occlusion(false,Geometry::unavailable,failed,inconclusive) == failed);
    CHECK(occlusion(true,Geometry::matched,verified,failed) == failed);
    CHECK(occlusion(true,Geometry::matched,verified,verified) == verified);

    const Box home{-500,40,-180,280}, moved{-501,40,-181,280}, crossing{-160,40,160,280};
    CHECK(connection_verdict(true,position(moved,home)) == failed);
    CHECK(connection_verdict(true,position(std::nullopt,home)) == inconclusive);
    CHECK(connection_verdict(false,position(std::nullopt,home)) == failed);
    CHECK(combine(connection_verdict(true,position(moved,home)),geometry_verdict(position(crossing,crossing))) == failed);
    CHECK(connection_verdict(true,position(home,home)) == verified);

    const WindowGeometry normal_window{home,home,home,false};
    FocusGeometryObservation restored_after_move{normal_window};
    CHECK(restored_after_move.observe({home,home,moved,false}) == failed); // Candidate moved the client.
    CHECK(restored_after_move.observe(normal_window) == verified); // Rollback restored it.
    CHECK(restored_after_move.verdict == failed);
    CHECK(combine(restored_after_move.verdict,focus({true,false,true,false,true})) == failed);
    FocusGeometryObservation minimized_window{{home,home,home,true}};
    CHECK(minimized_window.observe({home,moved,moved,true}) == verified); // Ignore the iconic placeholder.
    CHECK(minimized_window.observe(normal_window) == verified); // Allow temporary nonactivating restore.
    CHECK(minimized_window.observe(normal_window,true) == failed); // A candidate rollback must re-minimize.
    CHECK(minimized_window.observe({moved,std::nullopt,std::nullopt,true}) == failed); // Normal position moved.
    CHECK(minimized_window.observe({home,moved,moved,true},true) == verified && minimized_window.verdict == failed);
    FocusGeometryObservation missing_geometry{normal_window};
    CHECK(missing_geometry.observe({home,std::nullopt,home,false}) == inconclusive);
    CHECK(missing_geometry.observe(normal_window) == verified && missing_geometry.verdict == inconclusive);
    CHECK(missing_geometry.observe({std::nullopt,moved,std::nullopt,false}) == failed);
    CHECK(focus_geometry(normal_window,{home,moved,home,false},true) == failed); // Moved while temporarily restored.
    CHECK(focus_geometry(normal_window,{std::nullopt,moved,moved,true},true) == inconclusive);
    CHECK(focus_geometry(normal_window,{home,moved,moved,true},false) == failed);

    constexpr char target_key[] = "win32:window:42:7:9";
    const ExpectedFrame expected{MAA_WS_TARGET_WINDOW,MAA_WS_SCOPE_WINDOW,MAA_WS_METHOD_GDI,42,7,target_key,320,240};
    MaaWSFrameInfo source{};
    source.method = MAA_WS_METHOD_GDI;
    source.target_type = MAA_WS_TARGET_WINDOW; source.scope = MAA_WS_SCOPE_WINDOW;
    source.native_id = 42; source.process_id = 7;
    std::copy_n(target_key,sizeof(target_key),source.source_key);
    source.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY;
    source.coordinate_unit = MAA_WS_UNIT_PHYSICAL_PIXEL; source.coordinate_space = MAA_WS_SPACE_DESKTOP;
    source.axis = MAA_WS_AXIS_X_RIGHT_Y_DOWN; source.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    source.desktop_rect = {-500,40,320,240}; source.content_rect = {0,0,320,240};
    source.pixel_width = 320; source.pixel_height = 240;
    const ImageShape image{320,240,3,960,true};
    const auto check = [&](const MaaWSFrameInfo& f) { return frame_contract(f,expected,image,home); };
    CHECK(check(source).verdict() == verified);
    CHECK(frame_contract(source,expected,image,std::nullopt).verdict() == inconclusive);
    CHECK(frame_contract(source,expected,image,moved).verdict() == failed);
    CHECK(!frame_contract(source,expected,{320,240,3,959,true},home).image);
    auto bad_source = source;
    bad_source.valid_fields &= ~MAA_WS_VALID_IDENTITY;
    CHECK(!check(bad_source).identity_valid && check(bad_source).identity && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.valid_fields &= ~MAA_WS_VALID_GEOMETRY;
    CHECK(!check(bad_source).geometry_valid && check(bad_source).desktop && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.coordinate_unit = MAA_WS_UNIT_POINT;
    CHECK(!check(bad_source).coordinates && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.coordinate_space = MAA_WS_SPACE_SOURCE;
    CHECK(!check(bad_source).coordinates && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.scope = MAA_WS_SCOPE_SCREEN;
    CHECK(!check(bad_source).identity && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.source_key[0] = 'x';
    CHECK(!check(bad_source).identity && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.pixel_height = 239;
    CHECK(!check(bad_source).pixels && check(bad_source).content && check(bad_source).image && check(bad_source).verdict() == failed);
    bad_source = source; bad_source.content_rect = {0,1,320,239};
    CHECK(!check(bad_source).content && check(bad_source).pixels && check(bad_source).image && check(bad_source).verdict() == failed);
    CHECK(frame_contract(bad_source,expected,image,std::nullopt).verdict() == failed);

    using enum OcclusionPixels;
    OcclusionObservation visible{{initial},true};
    CHECK(visible.observe(true,Geometry::matched,verified,queued,true,target) == inconclusive && visible.pending());
    CHECK(visible.observe(true,Geometry::matched,verified,updated,true,cover) == verified && !visible.pending());
    OcclusionObservation wrong_cover{{initial},true}, background{{initial},false}, background_cover{{initial},false};
    CHECK(wrong_cover.observe(true,Geometry::matched,verified,updated,true,target) == failed && !wrong_cover.pending());
    CHECK(background.observe(true,Geometry::matched,verified,updated,true,target) == verified);
    CHECK(background_cover.observe(true,Geometry::matched,verified,updated,true,cover) == inconclusive && !background_cover.pending());
    OcclusionObservation lost_read{{initial},true}, lost_source{{initial},true}, lost_control{{initial},true}, bad_tag{{initial},true};
    OcclusionObservation missing_controlled{{initial},true}, moved_during_read{{initial},true}, independent_error{{initial},true};
    const auto wait_error = occlusion_read_contract(true,MAA_WS_TIMEOUT);
    CHECK(lost_read.observe(false,Geometry::unavailable,wait_error,std::nullopt,false,invalid) == inconclusive && !lost_read.pending());
    CHECK(missing_controlled.observe(true,Geometry::matched,wait_error,std::nullopt,false,invalid) == failed && !missing_controlled.pending());
    CHECK(moved_during_read.observe(false,Geometry::changed,wait_error,std::nullopt,false,invalid) == failed);
    CHECK(independent_error.observe(false,Geometry::unavailable,occlusion_read_contract(true,MAA_WS_SOURCE_MISMATCH),
                                    std::nullopt,false,invalid) == failed);
    CHECK(lost_source.observe(false,Geometry::unavailable,failed,queued,true,target) == failed && !lost_source.pending());
    CHECK(lost_control.observe(false,Geometry::matched,verified,updated,true,cover) == inconclusive && !lost_control.pending());
    CHECK(bad_tag.observe(true,Geometry::matched,verified,{{{0,11,3,101},151}},true,cover) == failed && !bad_tag.pending());
    OcclusionObservation stale{{initial},true};
    for (unsigned i=0; i<marker_attempts; ++i) {
        CHECK(stale.pending());
        CHECK(stale.observe(true,Geometry::matched,verified,{{{1,11+i,3,101+i},151+i}},true,target) == inconclusive);
    }
    CHECK(!stale.pending());
    OcclusionObservation after_reconnect{{.previous=reconnected,.expected_marker=3},true};
    CHECK(after_reconnect.observe(true,Geometry::matched,verified,{{{2,13,3,151},152}},true,target) == inconclusive && after_reconnect.pending());
    CHECK(after_reconnect.observe(true,Geometry::matched,verified,{{{3,14,3,153},154}},true,cover) == verified && !after_reconnect.pending());

    MaaWSMonitorInfo output{};
    output.struct_size = sizeof(output); output.index = 3; output.native_id = 24;
    output.identity_scope = MAA_WS_IDENTITY_SESSION; output.layout_token = 15;
    constexpr char output_key[] = "synthetic-output-3";
    std::copy_n(output_key,sizeof(output_key),output.monitor_key);
    output.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY | MAA_WS_VALID_ROTATION;
    output.desktop_rect = {-320,-160,320,160}; output.pixel_width = 320; output.pixel_height = 160;
    output.coordinate_unit = MAA_WS_UNIT_PHYSICAL_PIXEL; output.coordinate_space = MAA_WS_SPACE_DESKTOP;
    output.axis = MAA_WS_AXIS_X_RIGHT_Y_DOWN;
    source.method = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    source.target_type = MAA_WS_TARGET_MONITOR; source.scope = MAA_WS_SCOPE_SCREEN;
    source.native_id = 24; source.process_id = 0;
    std::copy_n(output_key,sizeof(output_key),source.source_key);
    source.valid_fields = output.valid_fields | MAA_WS_VALID_MONITOR;
    source.desktop_rect = output.desktop_rect; source.content_rect = {0,0,320,160};
    source.pixel_height = 160; source.layout_before = source.layout_after = 15;
    source.monitor = output;
    const ExpectedFrame full{MAA_WS_TARGET_MONITOR,MAA_WS_SCOPE_SCREEN,MAA_WS_METHOD_DXGI_DESKTOP_DUP,24,0,output_key,320,160};
    CHECK(frame_contract(source,full,{320,160,3,960,true},Box{-320,-160,0,0}).verdict() == verified);
    CHECK(output_contract(source,output).matches());
    CHECK(desktop_missing_frame(false,true,MAA_WS_TIMEOUT) == inconclusive);
    CHECK(desktop_missing_frame(false,true,MAA_WS_DEADLINE_EXCEEDED) == inconclusive);
    CHECK(desktop_missing_frame(true,true,MAA_WS_TIMEOUT) == failed);
    CHECK(desktop_missing_frame(false,true,MAA_WS_SOURCE_MISMATCH) == failed);
    CHECK(desktop_missing_frame(false,true,MAA_WS_OK) == failed);
    CHECK(desktop_missing_frame(false,false,MAA_WS_TIMEOUT) == failed);
    CHECK(combine(desktop_missing_frame(false,true,MAA_WS_TIMEOUT),failed) == failed); // Independent cleanup failure.
    bad_source = source; bad_source.monitor.monitor_key[0] = 'x';
    CHECK(!output_contract(bad_source,output).identity);
    bad_source = source; bad_source.monitor.native_id = 25;
    CHECK(!output_contract(bad_source,output).identity);
    bad_source = source; bad_source.valid_fields &= ~MAA_WS_VALID_MONITOR;
    CHECK(!output_contract(bad_source,output).matches());
    bad_source = source; bad_source.monitor.rotation = 90;
    CHECK(!output_contract(bad_source,output).geometry);
    bad_source = source; bad_source.layout_after = 16;
    CHECK(!output_contract(bad_source,output).layout);

    // Independently specified probe locations/colors for output 3, tokens 7 and 8.
    const auto fixture = [](int x,int y,unsigned epoch) -> uint32_t {
        if (x == 40 && y == 20) return 0x1341d9;
        if (x == 260 && y == 30) return 0xc32e17;
        if (x == 60 && y == 130) return 0x5fc828;
        if (x == 240 && y == 140) return 0x21bbf1;
        if (x == 20 && y == 80) return epoch == 1 ? 0xcb3577 : 0xcb3585;
        if ((x == 60 || x == 140 || x == 220 || x == 300) && y == 90) return 0xcb3515;
        if ((x == 100 || x == 180 || x == 260) && y == 80) return 0xcb3515;
        return 0;
    };
    const auto first_pattern = output_pixels([&](int x,int y){ return fixture(x,y,1); },320,160,3);
    const auto next_pattern = output_pixels([&](int x,int y){ return fixture(x,y,2); },320,160,3);
    CHECK(first_pattern.direction && first_pattern.marker == 1 && next_pattern.direction && next_pattern.marker == 2);
    CHECK(output_pixels([&](int x,int y){ return fixture(x,y,1); },320,160,4).marker == 0);
    CHECK(!output_pixels([&](int x,int y){ return fixture(319-x,y,2); },320,160,3).direction);
    CHECK(!output_pixels([](int,int){ return 0u; },320,160,3).direction);
    CHECK(output_pixels([&](int x,int y){ return x == 20 && y == 80 ? 0u : fixture(x,y,2); },320,160,3).marker == 0);

    const auto live_residual = quiet_resources(baseline,warm,{101,10},baseline);
    const auto destroyed_settled = quiet_resources(baseline,warm,baseline,baseline);
    CHECK(live_residual == inconclusive && destroyed_settled == verified);
    CHECK(quiet_resources(baseline,{},baseline,baseline) == inconclusive);
    CHECK(quiet_resources(baseline,warm,baseline,{100,11}) == inconclusive);
    CHECK(quiet_resources(zero,zero,zero,zero) == verified);
    CHECK(combine(live_residual,destroyed_settled) == inconclusive);
    CHECK(combine(running_resources(warm,{147,20}),live_residual) == failed);

    CHECK(foreground(false,true,true) == Foreground::none);
    CHECK(foreground(true,true,false) == Foreground::target);
    CHECK(foreground(true,false,true) == Foreground::control);
    CHECK(foreground(true,false,false) == Foreground::other);
    CHECK(foreground_name(Foreground::none) == "none" && foreground_name(Foreground::other) == "other");
    ForegroundTransitions<Foreground> transitions;
    CHECK(transitions.change(Foreground::none) && !transitions.change(Foreground::none));
    CHECK(transitions.change(Foreground::control) && transitions.change(Foreground::other) && transitions.change(Foreground::none));
    std::puts("delivery_bounds=verified marker_retry=verified geometry_missing=77 independent_failure=1 inactive_residual=77 destroyed_settled=0 foreground_none=distinct");
    return 0;
}
