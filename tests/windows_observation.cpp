// Manual-only desktop observation. Never write images, window handles or titles.
#include "desktop_observation.hpp"
#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/ScreencapMgr.h"
#include "maa-capture/Windows/SafeWindows.hpp"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <string_view>
#include <thread>

#include "windows_manager_access.hpp"
#include "windows_owned_window.hpp"

namespace {
using namespace mws;
using namespace observation;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto class_name = L"MwsDesktopObservation";
constexpr COLORREF palette[] = {RGB(255,0,0), RGB(0,255,0), RGB(0,0,255), RGB(255,255,255)};
constexpr COLORREF marker_colors[] = {RGB(0,255,255), RGB(255,255,0), RGB(0,128,255)};

Foreground foreground_state(HWND h, HWND target, HWND control) {
    return foreground(h != nullptr, h == target, h == control);
}
using Window = OwnedWindow;
struct State;
struct Watch {
    State snapshot(const char* phase_name, const char* method, bool require_restored = false);
    HWND target, control;
    bool connected = false;
    std::atomic_bool activated{false}, disturbed{false};
    std::atomic<const char*> phase{"prepare"};
    std::mutex sample_mutex;
    ForegroundTransitions<Foreground> poll;
    std::optional<FocusGeometryObservation> geometry; // Only the owning thread records geometry.
    Foreground sample() {
        std::lock_guard lock(sample_mutex);
        const auto state = foreground_state(GetForegroundWindow(),target,control);
        if (poll.change(state))
            std::printf("event=foreground phase=%s focus=%s t_ns=%llu\n",phase.load(),
                        foreground_name(state).data(),capture_clock_ns());
        if (state == Foreground::target) activated = true;
        if (state == Foreground::none || state == Foreground::other) disturbed = true;
        return state;
    }
};
// Only the window's owning thread reads this pointer.
thread_local Watch* active_watch = nullptr;
// Stable through WM_PAINT and WM_PRINT; unrelated to the change-driving pulse.
unsigned marker = 1;
void paint_marker(HWND target, unsigned value) {
    marker = value;
    InvalidateRect(target,nullptr,FALSE);
    UpdateWindow(target);
}
LRESULT CALLBACK procedure(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ACTIVATE && active_watch && h == active_watch->target) {
        if (LOWORD(wp) != WA_INACTIVE) active_watch->activated = true;
        std::printf("event=target_activate active=%d phase=%s t_ns=%llu\n", LOWORD(wp) != WA_INACTIVE, active_watch->phase.load(), capture_clock_ns());
    }
    if (msg != WM_PAINT && msg != WM_PRINT && msg != WM_PRINTCLIENT) return DefWindowProcW(h, msg, wp, lp);
    PAINTSTRUCT ps{};
    HDC dc = msg == WM_PAINT ? BeginPaint(h, &ps) : reinterpret_cast<HDC>(wp);
    for (int i=0; i<4; ++i) {
        LONG x = (i%2)*160, y = (i/2)*120;
        RECT area{x,y,x+160,y+120};
        auto brush = CreateSolidBrush(GetWindowLongPtrW(h,GWLP_USERDATA) ? RGB(255,0,255) : palette[i]);
        if (brush) { FillRect(dc, &area, brush); DeleteObject(brush); }
    }
    RECT tag{264,192,296,224};
    auto brush = CreateSolidBrush(marker_colors[marker-1]);
    if (brush) { FillRect(dc,&tag,brush); DeleteObject(brush); }
    if (msg == WM_PAINT) EndPaint(h, &ps);
    return 0;
}
void pump(int ms) {
    const auto end = Clock::now() + std::chrono::milliseconds(ms);
    do {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        std::this_thread::sleep_for(2ms);
    } while (Clock::now() < end);
}
bool client_rect(HWND h, RECT& r) {
    if (!GetClientRect(h,&r)) return false;
    POINT a{r.left,r.top}, b{r.right,r.bottom};
    if (!ClientToScreen(h,&a) || !ClientToScreen(h,&b)) return false;
    r = {a.x,a.y,b.x,b.y};
    return true;
}
Box as_box(const RECT& r) { return {int(r.left),int(r.top),int(r.right),int(r.bottom)}; }
std::optional<Box> client_box(HWND h) {
    RECT r{};
    if (!client_rect(h,r)) return std::nullopt;
    return as_box(r);
}
WindowGeometry window_geometry(HWND h) {
    WindowGeometry geometry;
    WINDOWPLACEMENT placement{sizeof(placement)};
    if (GetWindowPlacement(h,&placement)) geometry.normal = as_box(placement.rcNormalPosition);
    RECT window{};
    if (GetWindowRect(h,&window)) geometry.window = as_box(window);
    geometry.client = client_box(h);
    geometry.minimized = IsIconic(h) != FALSE;
    return geometry;
}
struct ReadTimes { uint64_t started, returned; };
struct FrameRead {
    std::optional<CaptureFrame> frame;
    ReadTimes times;
};
FrameRead read_frame(ScreencapMgr& manager, const char* timing_phase = nullptr) {
    const auto started = capture_clock_ns();
    auto frame = manager.screencap();
    const auto returned = capture_clock_ns();
    if (timing_phase) std::printf("event=timing phase=%s us=%llu\n",timing_phase,(returned-started)/1000);
    return {std::move(frame),{started,returned}};
}
struct FrameAudit { Delivery delivery; Verdict contract; bool delivery_ok; };
FrameAudit audit_frame(const char* phase, unsigned index, const CaptureFrame& frame, ExpectedFrame expected,
                       std::optional<Box> live, ReadTimes times) {
    const auto& f = frame.source;
    const auto& d = f.desktop_rect;
    const auto& c = f.content_rect;
    const auto& image = frame.image;
    const auto& s = frame.sample;
    const auto check = frame_contract(f,expected,{image.cols,image.rows,image.channels(),image.step,image.readable_span() != 0},live);
    const Delivery delivery{{0,s.sample_id,s.session_id,s.sampled_at_ns},s.delivered_at_ns};
    const bool delivered = legal_delivery(delivery,times.started,times.returned);
    const auto r = live.value_or(Box{});
    std::printf("event=frame_geometry phase=%s index=%u method=%llu target_type=%u scope=%u valid_fields=%u "
                "unit=%u space=%u axis=%u pixel_semantics=%u desktop=%.17g,%.17g,%.17g,%.17g "
                "content=%.17g,%.17g,%.17g,%.17g pixels=%u,%u image=%d,%d,%d stride=%zu expected_size=%d,%d "
                "live_known=%d live=%d,%d,%d,%d method_ok=%d identity_valid=%d identity_ok=%d coordinates_ok=%d "
                "geometry_valid=%d desktop_ok=%d pixel_size_ok=%d content_rect_ok=%d image_ok=%d\n",
                phase,index,f.method,f.target_type,f.scope,f.valid_fields,f.coordinate_unit,f.coordinate_space,f.axis,f.pixel_semantics,
                d.x,d.y,d.width,d.height,c.x,c.y,c.width,c.height,f.pixel_width,f.pixel_height,image.cols,image.rows,image.channels(),image.step,
                expected.width,expected.height,bool(live),r.left,r.top,r.right,r.bottom,check.method,check.identity_valid,check.identity,
                check.coordinates,check.geometry_valid,check.desktop,check.pixels,check.content,check.image);
    return {delivery,combine(check.verdict(),delivered ? verified : failed),delivered};
}
void log_sample(const char* phase, unsigned index, const CaptureFrame& frame, ReadTimes times, const FrameAudit& audit,
                bool target_pixels, bool covered_pixels) {
    const auto& s = frame.sample;
    std::printf("event=sample phase=%s index=%u marker=%u frame=%llu sample=%llu session=%llu sampled_ns=%llu delivered_ns=%llu "
                "native_ns=%llu native_clock=%u call_ns=%llu return_ns=%llu flags=%u delivery_ok=%d target=%d covered=%d contract=%d\n",
                phase,index,audit.delivery.sample.marker,frame.source.frame_id,s.sample_id,s.session_id,s.sampled_at_ns,s.delivered_at_ns,
                s.native_sampled_at_ns,s.native_clock,times.started,times.returned,s.flags,audit.delivery_ok,target_pixels,covered_pixels,exit_code(audit.contract));
}
uint32_t pixel_color(const Image& image, int x, int y) {
    const auto* p = image.data + std::size_t(y)*image.step + std::size_t(x)*3;
    return RGB(p[2],p[1],p[0]);
}
std::string window_key(uint64_t id, uint64_t pid) {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)) return {};
    const uint64_t process_start = (uint64_t(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    return "win32:window:" + std::to_string(id) + ":" + std::to_string(pid) + ":" + std::to_string(process_start);
}
struct FrameEvidence {
    Delivery delivery;
    Verdict contract;
    bool target_pixels, covered_pixels;
};
FrameEvidence frame_evidence(const char* phase, unsigned index, const CaptureFrame& frame, HWND target,
                            uint64_t allowed, std::optional<Box> client, ReadTimes times) {
    const auto id = reinterpret_cast<uintptr_t>(target);
    const auto pid = GetCurrentProcessId();
    const auto key = window_key(id,pid);
    auto audit = audit_frame(phase,index,frame,{MAA_WS_TARGET_WINDOW,MAA_WS_SCOPE_WINDOW,allowed,id,pid,key,320,240},client,times);
    bool target_pixels = false, covered_pixels = false;
    if (audit.contract != failed) {
        auto pixel = [&](int x, int y) { return pixel_color(frame.image,x,y); };
        const auto tag = pixel(280,208);
        for (unsigned i=0; i<std::size(marker_colors); ++i)
            if (tag == marker_colors[i]) audit.delivery.sample.marker = i+1;
        bool other_pixels = true;
        for (int i=1; i<4; ++i) other_pixels &= pixel(80+i%2*160,60+i/2*120) == palette[i];
        const auto first = pixel(80,60);
        target_pixels = other_pixels && first == palette[0];
        covered_pixels = other_pixels && first == RGB(255,0,255);
    }
    log_sample(phase,index,frame,times,audit,target_pixels,covered_pixels);
    return {audit.delivery,audit.contract,target_pixels,covered_pixels};
}
bool first_sample(const CaptureFrame& frame) {
    return frame.sample.flags == MAA_WS_SAMPLE_NEW || frame.sample.flags == (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING);
}
CaptureTarget owned(HWND h) {
    return CaptureTarget::window(reinterpret_cast<uintptr_t>(h), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId());
}
struct State {
    WindowGeometry geometry;
    LONG_PTR style{}, extended{};
    DWORD flags{};
    COLORREF key{};
    BYTE alpha{255};
    bool known{};
    bool matches(const State& b) const {
        return known && b.known && focus_geometry(geometry,b.geometry,geometry.minimized) == verified &&
               style == b.style && extended == b.extended && flags == b.flags && key == b.key && alpha == b.alpha &&
               geometry.minimized == b.geometry.minimized;
    }
};
State Watch::snapshot(const char* phase_name, const char* method, bool require_restored) {
    phase = phase_name;
    HWND h = target;
    State s;
    s.geometry = window_geometry(h);
    s.known = s.geometry.normal && (s.geometry.minimized || (s.geometry.window && s.geometry.client));
    const auto checkpoint = geometry ? geometry->observe(s.geometry,require_restored) : inconclusive;
    auto read_style = [&](int index) {
        SetLastError(ERROR_SUCCESS);
        const auto value = GetWindowLongPtrW(h,index);
        if (!style_known(value,GetLastError())) s.known = false;
        return value;
    };
    s.style = read_style(GWL_STYLE);
    s.extended = read_style(GWL_EXSTYLE);
    if (s.extended & WS_EX_LAYERED) {
        if (!GetLayeredWindowAttributes(h,&s.key,&s.alpha,&s.flags)) s.known = false;
        if (!(s.flags & LWA_ALPHA)) s.alpha = 255;
        if (!(s.flags & LWA_COLORKEY)) s.key = 0;
    }
    const auto fg = sample();
    const auto w = s.geometry.window.value_or(Box{}), c = s.geometry.client.value_or(Box{}), n = s.geometry.normal.value_or(Box{});
    std::printf("event=state t_ns=%llu phase=%s method=%s focus=%s window=%d,%d,%d,%d client=%d,%d,%d,%d normal=%d,%d,%d,%d iconic=%d style=%lld ex=%lld alpha=%u flags=%lu known=%d geometry_verdict=%d\n",
        capture_clock_ns(), phase_name, method, foreground_name(fg).data(),
        w.left,w.top,w.right,w.bottom,c.left,c.top,c.right,c.bottom,n.left,n.top,n.right,n.bottom,
        s.geometry.minimized,static_cast<long long>(s.style),static_cast<long long>(s.extended),unsigned(s.alpha),s.flags,s.known,
        exit_code(checkpoint));
    return s;
}
// Forward to the actual builtins. Each multi-candidate first connect is a trial;
// subsequent connects reopen the ranked candidate. No synthetic frame source.
class Observed final : public ScreencapBase {
    std::shared_ptr<ScreencapBase> inner;
    Watch& watch;
    std::string name;
    bool trial;
public:
    Observed(std::shared_ptr<ScreencapBase> unit, Watch& w, std::string key, bool multiple)
        : inner(std::move(unit)), watch(w), name(std::move(key)), trial(multiple) {}
    void enable_diagnostics(bool enabled) override { inner->enable_diagnostics(enabled); }
    const MaaWSError& last_error() const override { return inner->last_error(); }
    bool validate_pending_frame(const CaptureFrame& frame) override { return inner->validate_pending_frame(frame); }
    void set_operation(std::shared_ptr<CaptureOperation> op) override {
        if (op) watch.snapshot(op->stage == MAA_WS_STAGE_CAPTURE ? "capture" : trial ? "trial" : "select", name.c_str());
        inner->set_operation(op);
        if (!op) watch.snapshot("unbound",name.c_str());
    }
    std::optional<CaptureFrame> screencap() override {
        auto frame = inner->screencap();
        std::printf("event=read method=%s phase=%s code=%u\n", name.c_str(), watch.phase.load(), frame ? 0u : last_error().code);
        watch.snapshot("read_done",name.c_str());
        return frame;
    }
    bool release_resources() override {
        const auto phase = release_phase(trial,watch.connected);
        watch.snapshot(phase.data(),name.c_str());
        const bool ok = inner->release_resources();
        watch.snapshot("released",name.c_str(),true);
        trial = false;
        return ok;
    }
};

uint64_t elapsed(Clock::time_point start);
Verdict focus_case(HWND target, HWND control, uint64_t method, bool strict, bool minimize) {
    paint_marker(target,1);
    ShowWindow(target, SW_SHOWNOACTIVATE);
    ShowWindow(control, SW_SHOW);
    SetForegroundWindow(control);
    WindowGeometry normal;
    if (minimize) {
        pump(150);
        normal = window_geometry(target);
        if (normal.minimized || !normal.normal || !normal.window || !normal.client) return inconclusive;
        ShowWindow(target, SW_SHOWMINNOACTIVE);
    }
    pump(150);
    LASTINPUTINFO before{sizeof(before)}, after{sizeof(after)};
    std::printf("event=case requested=%llu strict=%d minimized=%d\n", method, strict, minimize);
    const auto fg = foreground_state(GetForegroundWindow(),target,control);
    if (fg != Foreground::control || !GetLastInputInfo(&before) || bool(IsIconic(target)) != minimize) {
        std::printf("event=control_unavailable focus=%s\n",foreground_name(fg).data());
        return inconclusive;
    }
    Watch watch{target,control};
    const auto baseline = watch.snapshot("before","none");
    if (!baseline.known || baseline.geometry.minimized != minimize || watch.activated || watch.disturbed) return inconclusive;
    auto geometry_baseline = baseline.geometry;
    if (minimize) {
        // Keep rcNormalPosition from the iconic baseline; use pre-minimize
        // screen rectangles only when the target is temporarily restored.
        geometry_baseline.window = normal.window;
        geometry_baseline.client = normal.client;
    }
    watch.geometry.emplace(FocusGeometryObservation{geometry_baseline});
    active_watch = &watch;
    struct Reset { ~Reset() { active_watch = nullptr; } } reset;
    std::jthread observer([&](std::stop_token stop) {
        while (!stop.stop_requested()) { watch.sample(); std::this_thread::sleep_for(1ms); }
    });
    const uint64_t allowed = (method ? method : available_builtin_methods() & ~Method_DXGI_DesktopDup) &
        (strict ? ~(Method_ScreenDC | Method_DXGI_DesktopDup_Window) : ~uint64_t{0});
    Verdict capture_verdict = failed;
    State inactive;
    auto start = Clock::now();
    {
        CaptureOptions opts{owned(target), method};
        opts.policy.flags = strict ? MAA_WS_POLICY_STRICT_BACKGROUND : 0;
        ScreencapMgr manager(opts);
        auto& candidates = ScreencapMgrTestAccess::build_and_access_units(manager);
        for (auto& [name,unit] : candidates) {
            if (strict && (name == "ScreenDC" || name == "DXGI_DesktopDup_Window")) return failed;
            unit = std::make_shared<Observed>(unit,watch,name,candidates.size()>1);
        }
        start = Clock::now();
        watch.connected = manager.connect();
        std::printf("event=timing phase=connect us=%llu\n",elapsed(start));
        watch.snapshot("after_connect",manager.selected_unit_name().c_str());
        std::printf("event=connected ok=%d selected=%s code=%u\n",watch.connected,manager.selected_unit_name().c_str(),watch.connected ? 0u : manager.last_error().code);
        MarkerObservation marker_check{};
        uint64_t selected = 0;
        for (unsigned i=0; watch.connected && (!i || marker_check.pending()); ++i) {
            if (i == 1) paint_marker(target,2);
            if (i) pump(150);
            const char* phase = i ? "subsequent" : "first";
            watch.snapshot(i ? "before_subsequent" : "before_first",manager.selected_unit_name().c_str());
            const auto [frame,times] = read_frame(manager,phase);
            const auto state = watch.snapshot(phase,manager.selected_unit_name().c_str());
            if (frame) {
                const auto evidence = frame_evidence(phase,i,*frame,target,allowed,state.geometry.client,times);
                const auto delivered_method = frame->source.method;
                const bool same_method = manager.selected_unit_name() == method_name(delivered_method) && (!i || selected == delivered_method);
                const auto contract = same_method && evidence.target_pixels ? evidence.contract : failed;
                if (!i) {
                    selected = delivered_method;
                    marker_check.previous = evidence.delivery;
                    capture_verdict = evidence.delivery.sample.marker == 1 && first_sample(*frame) ? contract : failed;
                    marker_check.finished = capture_verdict != verified;
                } else {
                    capture_verdict = marker_check.observe(evidence.delivery,frame->sample.flags == MAA_WS_SAMPLE_NEW,contract);
                }
            } else {
                capture_verdict = failed;
                marker_check.finished = true;
            }
            std::printf("event=delivery index=%u ok=%d method=%llu flags=%u code=%u verdict=%d retry=%d\n",i,capture_verdict == verified,
                frame ? frame->source.method : 0ULL,frame ? frame->sample.flags : 0u,frame ? 0u : manager.last_error().code,
                exit_code(capture_verdict),marker_check.pending());
        }
        std::printf("event=marker_result attempts=%u limit=%u verdict=%d\n",marker_check.attempts,marker_attempts,exit_code(capture_verdict));
        start = Clock::now();
        manager.inactive();
        std::printf("event=timing phase=inactive us=%llu\n",elapsed(start));
        inactive = watch.snapshot("inactive","none",true);
        if (ScreencapMgrTestAccess::cleanup_failed(manager)) capture_verdict = failed;
        start = Clock::now();
    }
    std::printf("event=timing phase=destroy us=%llu\n",elapsed(start));
    pump(100);
    const auto final = watch.snapshot("destroyed","none",true);
    observer.request_stop(); observer.join();
    const bool changed = !GetLastInputInfo(&after) || after.dwTime != before.dwTime;
    auto classify = [&](const State& state) {
        return focus({.strict=strict, .target_activated=watch.activated.load(), .input_changed=changed,
                      .control=!watch.disturbed, .restored=baseline.matches(state), .state_known=state.known});
    };
    const auto geometry_result = watch.geometry->verdict;
    const auto verdict = combine(geometry_result,combine(capture_verdict,combine(classify(inactive),classify(final))));
    std::printf("event=restore inactive=%d destroyed=%d\n",baseline.matches(inactive),baseline.matches(final));
    std::printf("event=focus_result activated=%d disturbed=%d input_changed=%d restored=%d capture_ok=%d capture_verdict=%d geometry_verdict=%d verdict=%d\n",
                watch.activated.load(),watch.disturbed.load(),changed,baseline.matches(final),capture_verdict == verified,
                exit_code(capture_verdict),exit_code(geometry_result),exit_code(verdict));
    return verdict;
}

Counts counts(const char* phase) {
    DWORD handles = 0;
    const bool handles_ok = GetProcessHandleCount(GetCurrentProcess(),&handles) != FALSE;
    SetLastError(ERROR_SUCCESS);
    const DWORD gdi = GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    const DWORD error = gdi ? ERROR_SUCCESS : GetLastError();
    std::printf("event=resources phase=%s handles=%lu handles_ok=%d gdi=%lu gdi_error=%lu t_ns=%llu\n",
                phase,handles,handles_ok,gdi,error,capture_clock_ns());
    return {handles,gdi,handles_ok && error == ERROR_SUCCESS};
}
uint64_t elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
}
template<class TogglePulse> Verdict soak(HWND h, TogglePulse set_pulse) {
    const auto method = MWS_FRAMEPOOL_AVAILABLE ? Method_FramePool : Method_PrintWindow;
    CaptureOptions options{owned(h),method};
    options.policy.flags = MAA_WS_POLICY_STRICT_BACKGROUND | MAA_WS_POLICY_DIAGNOSTICS |
                           (MWS_FRAMEPOOL_AVAILABLE ? MAA_WS_POLICY_FRAMEPOOL_CACHE : 0);
    options.policy.max_sample_age_ns = options.policy.connect_timeout_ns = options.policy.first_frame_timeout_ns = 5'000'000'000;
    options.policy.capture_timeout_ns = 500'000'000;
    Counts warm{}, end{};
    std::vector<uint64_t> times;
    unsigned frames = 0;
    bool warm_taken = false;
    std::optional<StreamSample> previous;
    Verdict capture_verdict = verified;
    const auto baseline = counts("before_connect");
    set_pulse(true);
    auto manager = std::make_unique<ScreencapMgr>(options);
    auto start = Clock::now();
    bool ok = manager->connect();
    std::printf("event=connect method=%s ok=%d us=%llu code=%u\n",method_name(method),ok,elapsed(start),ok ? 0u : manager->last_error().code);
    const auto stream = Clock::now();
    while (ok && Clock::now()-stream < 120s) {
        const auto [frame,read_times] = read_frame(*manager);
        const auto us = (read_times.returned-read_times.started)/1000;
        if (frame) {
            const auto evidence = frame_evidence("soak",frames,*frame,h,method,client_box(h),read_times);
            const auto& s = frame->sample;
            const StreamSample current{evidence.delivery,s.native_sampled_at_ns,s.native_clock};
            const bool reused = method == Method_FramePool && s.flags == MAA_WS_SAMPLE_REUSED;
            const bool advance = previous ? (s.flags == MAA_WS_SAMPLE_NEW || reused) && stream_progress(*previous,current,reused)
                                          : first_sample(*frame);
            ok = evidence.contract != failed && evidence.target_pixels && advance;
            capture_verdict = combine(capture_verdict,ok ? evidence.contract : failed);
            if (!ok) std::printf("event=soak_frame_failure index=%u contract=%d target=%d advance=%d\n",
                                 frames,exit_code(evidence.contract),evidence.target_pixels,advance);
            previous = current;
        } else ok = false;
        if (!ok) { std::printf("event=read_failure code=%u\n",frame ? 0u : manager->last_error().code); break; }
        if (!frames++) std::printf("event=first us=%llu\n",us);
        else times.push_back(us);
        if (!warm_taken && Clock::now()-stream >= 3s) {
            warm_taken = true;
            warm = counts("warm");
        }
        pump(150);
    }
    const auto duration = elapsed(stream);
    end = counts("end");
    set_pulse(false); // No fixture-driven GDI activity during either quiet period.
    start = Clock::now();
    manager->inactive();
    const auto inactive_us = elapsed(start);
    const bool cleanup = ScreencapMgrTestAccess::cleanup_failed(*manager);
    const auto inactive = counts("inactive");
    pump(1000);
    const auto inactive_one = counts("inactive_settled_1s");
    pump(2000);
    const auto inactive_three = counts("inactive_settled_3s");
    start = Clock::now();
    manager.reset();
    const auto destroy_us = elapsed(start);
    const auto destroyed = counts("destroyed");
    pump(1000);
    const auto destroyed_one = counts("settled_1s");
    pump(2000);
    const auto destroyed_three = counts("settled_3s");
    const auto t = summary(times);
    const auto running_verdict = running_resources(warm,end);
    const auto inactive_verdict = quiet_resources(baseline,inactive,inactive_one,inactive_three);
    const auto destroyed_verdict = quiet_resources(baseline,destroyed,destroyed_one,destroyed_three);
    const auto resource_verdict = combine(running_verdict,combine(inactive_verdict,destroyed_verdict));
    if (!ok || cleanup || times.empty() || duration < 120'000'000) capture_verdict = failed;
    const auto verdict = combine(capture_verdict,resource_verdict);
    std::printf("event=soak_result duration_us=%llu frames=%u failures=%d cleanup_failed=%d inactive_us=%llu destroy_us=%llu "
                "subsequent_n=%zu p50_us=%llu p95_us=%llu max_us=%llu capture_verdict=%d running_verdict=%d "
                "inactive_verdict=%d destroyed_verdict=%d resource_verdict=%d verdict=%d\n",
        duration,frames,!ok,cleanup,inactive_us,destroy_us,times.size(),t.median,t.p95,t.maximum,
        exit_code(capture_verdict),exit_code(running_verdict),exit_code(inactive_verdict),exit_code(destroyed_verdict),
        exit_code(resource_verdict),exit_code(verdict));
    return verdict;
}
Box bounds(const MaaWSMonitorInfo& monitor) {
    const auto& d = monitor.desktop_rect;
    return {int(d.x),int(d.y),int(d.x+d.width),int(d.y+d.height)};
}
Geometry observed_position(const char* phase, unsigned index, std::optional<Box> actual, Box expected) {
    const auto result = position(actual,expected);
    const auto r = actual.value_or(Box{});
    std::printf("event=position phase=%s index=%u geometry=%s actual=%d,%d,%d,%d expected=%d,%d,%d,%d\n",
                phase,index,geometry_name(result).data(),r.left,r.top,r.right,r.bottom,
                expected.left,expected.top,expected.right,expected.bottom);
    return result;
}
template<class F> auto timed(const char* phase, F call) {
    const auto start = Clock::now();
    auto result = call();
    std::printf("event=timing phase=%s us=%llu\n",phase,elapsed(start));
    return result;
}
struct TimedManager {
    std::unique_ptr<ScreencapMgr> manager;
    TimedManager(CaptureTarget target, uint64_t method)
        : manager(std::make_unique<ScreencapMgr>(CaptureOptions{target,method})) {}
    TimedManager(HWND target, uint64_t method) : TimedManager(owned(target),method) {}
    Verdict stop(Verdict result) {
        const bool clean = timed("inactive",[&] {
            manager->inactive();
            return !ScreencapMgrTestAccess::cleanup_failed(*manager);
        });
        return combine(result,clean ? verified : failed);
    }
    ~TimedManager() {
        const auto start = Clock::now();
        manager.reset();
        std::printf("event=timing phase=destroy us=%llu\n",elapsed(start));
    }
};
Verdict close_case(Window& target) {
    TimedManager test(target.h,Method_PrintWindow);
    auto& manager = *test.manager;
    if (!timed("connect",[&]{ return manager.connect(); })) return test.stop(failed);
    if (manager.selected_unit_name() != "PrintWindow") return test.stop(failed);
    const auto closed_target = target.h;
    if (!DestroyWindow(closed_target)) return test.stop(inconclusive);
    target.h = nullptr;
    const auto [frame,times] = read_frame(manager,"first_after_close");
    const auto code = manager.last_error().code;
    const bool same = manager.selected_unit_name() == "PrintWindow";
    if (frame) frame_evidence("first_after_close",0,*frame,closed_target,Method_PrintWindow,std::nullopt,times);
    std::printf("event=closed delivered=%d code=%u same_method=%d\n",bool(frame),code,same);
    return test.stop(!frame && same && (code == MAA_WS_TARGET_NOT_FOUND || code == MAA_WS_TARGET_CHANGED) ? verified : failed);
}
Verdict geometry_case(HWND target, Box home, Box crossing, uint64_t method) {
    std::printf("event=geometry method=%llu home=%d,%d,%d,%d crossing=%d,%d,%d,%d\n",method,
                home.left,home.top,home.right,home.bottom,crossing.left,crossing.top,crossing.right,crossing.bottom);
    if (observed_position("before_connect",0,client_box(target),home) != Geometry::matched) return inconclusive;
    const bool visible = method == Method_ScreenDC || method == Method_DXGI_DesktopDup_Window;
    TimedManager test(target,method);
    auto& manager = *test.manager;
    auto stop_at_home = [&](Verdict verdict) {
        const auto status = test.stop(verdict);
        return combine(status,geometry_verdict(observed_position("after_inactive",0,client_box(target),home)));
    };
    paint_marker(target,1);
    pump(150);
    auto connect_at_home = [&](const char* operation, const char* checkpoint, ReadTimes* times = nullptr) {
        const bool connected = timed(operation,[&]{
            const auto started = capture_clock_ns();
            const bool ok = manager.connect();
            if (times) *times = {started,capture_clock_ns()};
            return ok;
        });
        const auto geometry = observed_position(checkpoint,0,client_box(target),home);
        const auto code = connected ? 0u : manager.last_error().code;
        const bool selected = connected && manager.selected_unit_name() == method_name(method);
        const auto verdict = connection_verdict(selected,geometry);
        std::printf("event=geometry_connect phase=%s connected=%d selected_ok=%d code=%u verdict=%d\n",
                    operation,connected,selected,code,exit_code(verdict));
        return verdict;
    };
    if (const auto connected = connect_at_home("connect","after_connect"); connected != verified) return stop_at_home(connected);
    ReadTimes reconnect{};
    const unsigned first_marker = visible ? 2 : 1;
    if (visible) {
        // Move after connection but before consuming the pending sample.
        if (!SetWindowPos(target,nullptr,crossing.left,crossing.top,320,240,SWP_NOZORDER|SWP_NOACTIVATE)) return test.stop(inconclusive);
        pump(150);
        if (observed_position("before_crossing",0,client_box(target),crossing) != Geometry::matched) return test.stop(inconclusive);
        const auto [stale,times] = read_frame(manager,"crossing");
        const auto code = manager.last_error().code;
        const auto client = client_box(target);
        if (stale) frame_evidence("crossing",0,*stale,target,method,client,times);
        const auto after_read = observed_position("after_crossing",0,client,crossing);
        const auto status = test.stop(combine(!stale && code == MAA_WS_UNSUPPORTED_GEOMETRY &&
                                             manager.selected_unit_name() == method_name(method) ? verified : failed,
                                             geometry_verdict(after_read)));
        const auto after_inactive = observed_position("after_crossing_inactive",0,client_box(target),crossing);
        const auto crossing_verdict = combine(status,geometry_verdict(after_inactive));
        std::printf("event=crossing delivered=%d code=%u after_read=%s after_inactive=%s verdict=%d\n",
                    bool(stale),code,geometry_name(after_read).data(),geometry_name(after_inactive).data(),exit_code(crossing_verdict));
        if (crossing_verdict != verified) return crossing_verdict;
        if (!SetWindowPos(target,nullptr,home.left,home.top,320,240,SWP_NOZORDER|SWP_NOACTIVATE)) return inconclusive;
        paint_marker(target,first_marker);
        pump(150);
        if (observed_position("before_reconnect",0,client_box(target),home) != Geometry::matched) return inconclusive;
        if (const auto reconnected = connect_at_home("reconnect","after_reconnect",&reconnect); reconnected != verified) return stop_at_home(reconnected);
    }
    const auto [first,first_times] = read_frame(manager,"first");
    std::printf("event=geometry_first delivered=%d code=%u\n",bool(first),first ? 0u : manager.last_error().code);
    if (!first) return stop_at_home(failed);
    const auto client = client_box(target);
    const auto before = frame_evidence("first",0,*first,target,method,client,first_times);
    const auto first_position = observed_position("first",0,client,home);
    const bool from_connection = !visible || connection_sample(before.delivery,first_marker,first->sample.flags,reconnect.started,reconnect.returned);
    const bool first_ok = before.target_pixels && before.delivery.sample.marker == first_marker && first_sample(*first) &&
                          manager.selected_unit_name() == method_name(method) && from_connection;
    if (visible) std::printf("event=reconnect_sample expected_marker=%u connect_start_ns=%llu connect_return_ns=%llu ok=%d\n",
                             first_marker,reconnect.started,reconnect.returned,from_connection);
    const auto first_verdict = combine(first_ok ? before.contract : failed,geometry_verdict(first_position));
    if (first_verdict != verified) return stop_at_home(first_verdict);

    Window cover{CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,class_name,L"observation cover",WS_POPUP,
        home.left+40,home.top+30,80,60,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr)};
    if (!cover.h) return stop_at_home(inconclusive);
    SetLastError(ERROR_SUCCESS);
    if (!SetWindowLongPtrW(cover.h,GWLP_USERDATA,1) && GetLastError()) return stop_at_home(inconclusive);
    ShowWindow(cover.h,SW_SHOWNOACTIVATE);
    UpdateWindow(cover.h);
    const unsigned cover_marker = first_marker+1;
    paint_marker(target,cover_marker);
    const POINT probe{home.left+80,home.top+60};
    OcclusionObservation observation{{.previous=before.delivery,.expected_marker=cover_marker},visible};
    for (unsigned i=0; observation.pending(); ++i) {
        pump(i ? 150 : 200);
        const auto pre_geometry = observed_position("before_occlusion",i,client_box(target),home);
        const bool controlled_before = WindowFromPoint(probe) == cover.h;
        if (!controlled_before || pre_geometry != Geometry::matched) {
            const auto verdict = occlusion(controlled_before,pre_geometry,verified,inconclusive);
            std::printf("event=occlusion index=%u attempted=0 controlled_before=%d geometry=%s verdict=%d\n",
                        i,controlled_before,geometry_name(pre_geometry).data(),exit_code(verdict));
            return stop_at_home(verdict);
        }
        const auto [frame,times] = read_frame(manager,"occlusion");
        const auto code = frame ? 0u : manager.last_error().code;
        const bool controlled_after = WindowFromPoint(probe) == cover.h;
        const auto actual = client_box(target);
        const auto geometry = observed_position("after_occlusion",i,actual,home);
        const bool selected = manager.selected_unit_name() == method_name(method);
        const auto evidence = frame ? frame_evidence("occlusion",i,*frame,target,method,actual,times)
                                    : FrameEvidence{{},failed,false,false};
        const bool is_new = frame && frame->sample.flags == MAA_WS_SAMPLE_NEW;
        const bool progress = frame && advances_sample(observation.marker.previous,evidence.delivery,is_new);
        const auto contract = frame ? (selected && progress ? evidence.contract : failed) : occlusion_read_contract(selected,code);
        const auto pixels = evidence.target_pixels ? OcclusionPixels::target : evidence.covered_pixels ? OcclusionPixels::cover : OcclusionPixels::invalid;
        const auto verdict = observation.observe(controlled_after,geometry,contract,
            frame ? std::optional{evidence.delivery} : std::nullopt,is_new,pixels);
        std::printf("event=occlusion index=%u attempted=1 controlled_before=%d controlled=%d geometry=%s delivered=%d "
                    "code=%u target=%d covered=%d marker=%u selected_ok=%d sample_progress=%d contract=%d retry=%d verdict=%d\n",
                    i,controlled_before,controlled_after,geometry_name(geometry).data(),bool(frame),code,evidence.target_pixels,evidence.covered_pixels,
                    evidence.delivery.sample.marker,selected,progress,exit_code(contract),observation.pending(),exit_code(verdict));
        if (!observation.pending()) return stop_at_home(verdict);
    }
    return stop_at_home(inconclusive);
}

constexpr auto desktop_class_name = L"MwsDesktopObservationOutput";
struct DesktopPattern { uint32_t index; unsigned epoch = 1; bool painted = false; };
LRESULT CALLBACK desktop_procedure(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    if (msg != WM_PAINT) return DefWindowProcW(h,msg,wp,lp);
    auto* pattern = reinterpret_cast<DesktopPattern*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(h,&ps);
    RECT client{};
    if (pattern) {
        pattern->painted = false;
        if (dc && GetClientRect(h,&client)) {
            bool painted = FillRect(dc,&client,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))) != 0;
            auto paint = [&](Probe location, uint32_t color) {
                const auto p = output_offset(location,client.right,client.bottom);
                const LONG dx = client.right/48, dy = client.bottom/48;
                RECT area{p.x-dx,p.y-dy,p.x+dx+1,p.y+dy+1};
                if (auto brush = CreateSolidBrush(color)) {
                    painted &= FillRect(dc,&area,brush) != 0;
                    DeleteObject(brush);
                } else painted = false;
            };
            for (unsigned i=0; i<4; ++i) paint(direction_centres[i],direction_colors[i]);
            const auto token = output_token(pattern->index,pattern->epoch);
            for (unsigned i=0; i<sequence_probes; ++i) paint(sequence_centre(i),sequence_color((token >> (4*i)) & 15u));
            pattern->painted = painted;
        }
    }
    EndPaint(h,&ps);
    return 0;
}

bool desktop_control(HWND fixture, const DesktopPattern& pattern, const MaaWSMonitorInfo& monitor, Box output,
                     const char* phase, unsigned attempt) {
    const auto geometry = observed_position(phase,attempt,client_box(fixture),output);
    const bool on_output = reinterpret_cast<uintptr_t>(MonitorFromWindow(fixture,MONITOR_DEFAULTTONULL)) == monitor.native_id;
    auto owns = [&](Probe location) {
        const auto p = output_offset(location,output.right-output.left,output.bottom-output.top);
        return WindowFromPoint({output.left+p.x,output.top+p.y}) == fixture;
    };
    bool probes = on_output && geometry == Geometry::matched;
    if (probes) {
        for (auto p : direction_centres) probes &= owns(p);
        for (unsigned i=0; i<sequence_probes; ++i) probes &= owns(sequence_centre(i));
    }
    std::printf("event=desktop_fixture display=%u phase=%s attempt=%u painted=%d on_output=%d probes_owned=%d\n",
                monitor.index,phase,attempt,pattern.painted,on_output,probes);
    return pattern.painted && probes;
}
Verdict desktop_case(const MaaWSMonitorInfo& monitor, HINSTANCE instance) {
    const auto key = key_view(monitor.monitor_key);
    if (key.empty() || !monitor.native_id || !(monitor.valid_fields & MAA_WS_VALID_IDENTITY) ||
        !(monitor.valid_fields & MAA_WS_VALID_GEOMETRY) || !(monitor.valid_fields & MAA_WS_VALID_ROTATION) ||
        !physical_desktop(monitor.coordinate_unit,monitor.coordinate_space,monitor.axis) ||
        (monitor.identity_scope != MAA_WS_IDENTITY_PERSISTENT && monitor.identity_scope != MAA_WS_IDENTITY_SESSION) ||
        monitor.rotation != 0) {
        // DXGI does not implement rotated output. Do not substitute another display or adjust its configuration.
        std::printf("event=desktop_unavailable display=%u reason=descriptor identity_scope=%u rotation=%u valid_fields=%u\n",
                    monitor.index,monitor.identity_scope,monitor.rotation,monitor.valid_fields);
        return inconclusive;
    }
    const auto output = bounds(monitor);
    const int width = output.right-output.left, height = output.bottom-output.top;
    if (width < 64 || height < 64 || uint32_t(width) != monitor.pixel_width || uint32_t(height) != monitor.pixel_height ||
        !rect_matches(monitor.desktop_rect,output)) return inconclusive;
    DesktopPattern pattern{monitor.index};
    Window fixture{CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,desktop_class_name,L"observation output fixture",WS_POPUP,
        output.left,output.top,width,height,nullptr,nullptr,instance,&pattern)};
    if (!fixture.h) return inconclusive;
    ShowWindow(fixture.h,SW_SHOWNOACTIVATE);
    UpdateWindow(fixture.h);
    pump(200);
    if (!desktop_control(fixture.h,pattern,monitor,output,"desktop_before_connect",0)) return inconclusive;
    TimedManager test(CaptureTarget::monitor(key),Method_DXGI_DesktopDup); // Fixed output, no replay cache.
    auto& manager = *test.manager;
    const bool connected = timed("desktop_connect",[&]{ return manager.connect(); });
    const bool selected = manager.selected_unit_name() == method_name(Method_DXGI_DesktopDup);
    const auto& connect_error = manager.last_error();
    const auto connect_code = connected ? 0u : connect_error.code;
    std::printf("event=desktop_connect display=%u connected=%d selected_ok=%d code=%u\n",
                monitor.index,connected,selected,connect_code);
    if (!connected) {
        const bool controlled = desktop_control(fixture.h,pattern,monitor,output,"desktop_after_connect",0);
        // Fixed method; there is no selected unit until the connection sample commits.
        const bool method_ok = !connect_error.method || connect_error.method == Method_DXGI_DesktopDup;
        const auto verdict = desktop_missing_frame(controlled,method_ok,connect_code);
        std::printf("event=desktop_connect_no_frame display=%u code=%u controlled=%d method_ok=%d verdict=%d\n",
                    monitor.index,connect_code,controlled,method_ok,exit_code(verdict));
        return test.stop(verdict);
    }
    if (!selected) return test.stop(failed);
    const ExpectedFrame expected{MAA_WS_TARGET_MONITOR,MAA_WS_SCOPE_SCREEN,Method_DXGI_DesktopDup,monitor.native_id,0,key,width,height};
    MarkerObservation sequence{};
    for (unsigned i=0; !i || sequence.pending(); ++i) {
        if (i == 1) {
            pattern.epoch = 2;
            pattern.painted = false;
            InvalidateRect(fixture.h,nullptr,FALSE);
            UpdateWindow(fixture.h);
        }
        if (i) pump(150);
        if (!desktop_control(fixture.h,pattern,monitor,output,"desktop_before_read",i)) return test.stop(inconclusive);
        const auto [frame,times] = read_frame(manager,"desktop");
        const auto& error = manager.last_error();
        const auto code = frame ? 0u : error.code;
        const bool controlled = desktop_control(fixture.h,pattern,monitor,output,"desktop_after_read",i);
        const bool method = manager.selected_unit_name() == method_name(Method_DXGI_DesktopDup);
        if (!frame) {
            // A capture deadline can itself disconnect the selected provider.
            const bool disconnected_on_deadline = code == MAA_WS_DEADLINE_EXCEEDED && manager.selected_unit_name().empty();
            const bool method_ok = (method || disconnected_on_deadline) && (!error.method || error.method == Method_DXGI_DesktopDup);
            const auto verdict = desktop_missing_frame(controlled,method_ok,code);
            std::printf("event=desktop_read display=%u attempt=%u delivered=0 code=%u controlled=%d method_ok=%d verdict=%d\n",
                        monitor.index,i,code,controlled,method_ok,exit_code(verdict));
            return test.stop(verdict);
        }
        auto audit = audit_frame("desktop",i,*frame,expected,output,times);
        const auto output_check = output_contract(frame->source,monitor);
        audit.contract = combine(audit.contract,method && output_check.matches() ? verified : failed);
        OutputPixels pixels{};
        if (audit.contract == verified && controlled) {
            pixels = output_pixels([&](int x,int y) { return pixel_color(frame->image,x,y); },width,height,monitor.index);
            audit.delivery.sample.marker = pixels.marker;
        }
        log_sample("desktop",i,*frame,times,audit,pixels.direction,false);
        auto verdict = combine(audit.contract,controlled ? verified : inconclusive);
        if (!i) {
            if (!first_sample(*frame) || (verdict == verified && (!pixels.direction || pixels.marker != 1))) verdict = failed;
            sequence.previous = audit.delivery;
        } else {
            if (verdict == verified && !pixels.direction) verdict = failed;
            verdict = sequence.observe(audit.delivery,frame->sample.flags == MAA_WS_SAMPLE_NEW,verdict);
        }
        std::printf("event=desktop_read display=%u attempt=%u delivered=1 selected_ok=%d output_valid=%d output_identity_ok=%d "
                    "output_geometry_ok=%d output_layout_ok=%d direction_ok=%d marker=%u retry=%d verdict=%d\n",
                    monitor.index,i,method,output_check.monitor_valid,output_check.identity,output_check.geometry,output_check.layout,
                    pixels.direction,pixels.marker,i != 0 && sequence.pending(),exit_code(verdict));
        if ((!i && verdict != verified) || (i && !sequence.pending())) return test.stop(verdict);
    }
    return test.stop(inconclusive);
}

// Resolve the imported function, not just a same-named module on PATH.
bool runtime_matches(std::optional<bool> expected) {
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&MaaWSGetAbiVersion), &module)) return false;
    auto path = [](HMODULE m) {
        std::wstring value(32768, L'\0');
        const auto n = GetModuleFileNameW(m,value.data(),static_cast<DWORD>(value.size()));
        if (!n || n >= value.size()) return std::filesystem::path{};
        value.resize(n);
        return std::filesystem::path(value);
    };
    const auto exe = path(nullptr), dll = path(module);
    std::error_code error;
    if (exe.empty() || dll.empty() || !std::filesystem::equivalent(dll,exe.parent_path()/L"maa-capture.dll",error)) return false;
    const auto methods = MaaWSManagerGetAvailableMethods();
    const bool framepool = (methods & Method_FramePool) != 0;
    std::printf("event=runtime abi=%u methods=0x%llx framepool=%d expected_framepool=%d local_module=1\n",
                MaaWSGetAbiVersion(),methods,framepool,expected ? int(*expected) : -1);
    return MaaWSGetAbiVersion() == MAA_WS_ABI_VERSION && framepool == bool(MWS_FRAMEPOOL_AVAILABLE) &&
           (!expected || (framepool == *expected && (methods & Method_DXGI_DesktopDup)));
}
} // namespace

int main(int argc,char** argv) {
    if (!observation::authorized(argc, argv)) return 64;
    const auto mode = parse_mode(argv[1]);
    const auto framepool = expected_framepool(mode);
    std::setvbuf(stdout,nullptr,_IONBF,0);
    if (!runtime_matches(framepool)) return exit_code(failed);
    if (!SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return exit_code(inconclusive);
    MaaWSError error{};
    auto snapshot = mws::MonitorSnapshot::create(error);
    if (!snapshot || snapshot->items.empty()) return exit_code(inconclusive);
    WNDCLASSW wc{};
    wc.lpfnWndProc = framepool.has_value() ? desktop_procedure : procedure;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = framepool.has_value() ? desktop_class_name : class_name;
    if (!RegisterClassW(&wc)) return exit_code(failed);
    auto result = verified;
    if (framepool.has_value()) {
        for (const auto& monitor : snapshot->items) {
            std::printf("event=display index=%u mode=%s\n",monitor.index,argv[1]);
            const auto verdict = desktop_case(monitor,wc.hInstance);
            std::printf("event=desktop_result display=%u verdict=%d\n",monitor.index,exit_code(verdict));
            result = combine(result,verdict);
        }
        return exit_code(result);
    }
    for (const auto& monitor : snapshot->items) {
        const int x = int(monitor.desktop_rect.x)+40, y = int(monitor.desktop_rect.y)+40;
        std::printf("event=display index=%u mode=%s\n",monitor.index,argv[1]);
        Window target{CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,class_name,L"observation target",WS_POPUP,x,y,320,240,nullptr,nullptr,wc.hInstance,nullptr)};
        if (!target.h) return exit_code(inconclusive);
        ShowWindow(target.h,SW_SHOWNOACTIVATE); UpdateWindow(target.h); pump(100);
        // The close test must not leave a pulse thread using a destroyed or recycled HWND.
        if (mode == Mode::close) {
            result = combine(result,close_case(target));
            if (result == failed) return exit_code(result);
            continue;
        }
        std::jthread pulse;
        auto set_pulse = [&](bool enabled) {
            if (enabled) {
                // Change an unsampled pixel so change-driven capture can produce a new frame.
                pulse = std::jthread([h=target.h](std::stop_token stop) {
                    unsigned tick=0;
                    while (!stop.stop_requested()) {
                        HDC dc=GetDC(h);
                        if (dc) { SetPixel(dc,0,0,RGB(++tick%255,0,0)); ReleaseDC(h,dc); }
                        std::this_thread::sleep_for(16ms);
                    }
                });
            } else {
                pulse.request_stop();
                pulse.join();
            }
        };
        if (mode == Mode::soak) return exit_code(soak(target.h,set_pulse));
        set_pulse(true);
        if (mode == Mode::geometry) {
            for (const auto& other : snapshot->items) {
                Box crossing{};
                if (!straddle(bounds(monitor),bounds(other),crossing)) continue;
                const Box home{x,y,x+320,y+240};
                if (home.right > bounds(monitor).right || home.bottom > bounds(monitor).bottom) continue;
                const auto screen = geometry_case(target.h,home,crossing,Method_ScreenDC);
                if (screen != verified) return exit_code(screen);
                pump(5100);
                const auto roi = geometry_case(target.h,home,crossing,Method_DXGI_DesktopDup_Window);
                if (roi != verified) return exit_code(roi);
                for (auto background : {Method_GDI,Method_PrintWindow,Method_FramePool}) {
                    if (!(available_builtin_methods() & background)) continue;
                    result = combine(result,geometry_case(target.h,home,crossing,background));
                    if (result == failed) return exit_code(result);
                }
                return exit_code(result);
            }
            continue;
        }
        Window control{CreateWindowExW(WS_EX_TOOLWINDOW,class_name,L"observation control",WS_POPUP,x+400,y,120,90,nullptr,nullptr,wc.hInstance,nullptr)};
        if (!control.h) return exit_code(combine(result,inconclusive));
        const uint64_t method = mode == Mode::gdi ? Method_GDI : mode == Mode::framepool ? Method_FramePool :
            mode == Mode::print ? Method_PrintWindow : mode == Mode::screen ? Method_ScreenDC :
            mode == Mode::roi ? Method_DXGI_DesktopDup_Window : Method_None;
        if (method && !(available_builtin_methods() & method)) {
            if (method != Method_FramePool || MWS_FRAMEPOOL_AVAILABLE) return exit_code(failed);
            std::puts("event=not_applicable framepool=0");
            return exit_code(result);
        }
        // The preceding display may have consumed the process-wide 5 s foreground cooldown.
        if (&monitor != &snapshot->items.front()) pump(5100);
        result = combine(result,focus_case(target.h,control.h,method,mode == Mode::strict || mode == Mode::minimized,mode == Mode::minimized));
        if (result == failed) return exit_code(result);
    }
    return exit_code(mode == Mode::geometry ? inconclusive : result);
}
