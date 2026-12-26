// Opt-in real DXGI test. Check only pixels of its own windows; do not save images.
#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/Windows/DesktopDupWindowScreencap.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {
using namespace std::chrono_literals;
constexpr wchar_t window_class[] = L"MwsDxgiWindowRoiFixture";
constexpr int width = 100, height = 80;
constexpr uint64_t method = MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW;
constexpr unsigned char first_bgr[] {0, 0, 255};
constexpr unsigned char new_bgr[] {255, 0, 0};
using Clock = std::chrono::steady_clock;

long long log_stage(const char* name, Clock::time_point start, int attempt = 1) {
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
    std::printf("stage=%s attempt=%d elapsed_us=%lld\n", name, attempt, static_cast<long long>(elapsed_us));
    return elapsed_us;
}

bool report_runtime(const wchar_t* expected_dll) {
    // The address of the dllimport function is the resolved target, not an EXE thunk.
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&MaaWSGetAbiVersion), &module) ||
        GetProcAddress(module, "MaaWSGetAbiVersion") != reinterpret_cast<FARPROC>(&MaaWSGetAbiVersion)) {
        std::fputs("Cannot identify the module providing MaaWSGetAbiVersion.\n", stderr);
        return false;
    }
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) {
        std::fputs("Cannot read the imported DLL path.\n", stderr);
        return false;
    }
    path.resize(length);
    const auto utf8 = std::filesystem::path(path).u8string();
    std::printf("loaded_dll=%s\n", reinterpret_cast<const char*>(utf8.c_str()));
    if (expected_dll) {
        std::error_code error;
        if (!std::filesystem::equivalent(path, expected_dll, error)) {
            std::fputs("Imported DLL is not the expected file; no capture attempted.\n", stderr);
            return false;
        }
    }

    const auto abi = MaaWSGetAbiVersion();
    if (abi != MAA_WS_ABI_VERSION) {
        std::fprintf(stderr, "ABI mismatch: expected %u, loaded %u.\n", MAA_WS_ABI_VERSION, abi);
        return false;
    }
    MaaWSRuntimeInfo info {sizeof(MaaWSRuntimeInfo)};
    const auto features = MaaWSGetApiFeatures();
    if (!MaaWSGetRuntimeInfo(&info)) return false;
    std::printf("runtime abi=%u features=0x%llx version=%s commit=%s platform=%s architecture=%s\n", abi,
        static_cast<unsigned long long>(features), info.version, info.commit, info.platform, info.architecture);
    constexpr uint64_t required = MAA_WS_FEATURE_SAMPLE_INFO | MAA_WS_FEATURE_DXGI_CACHE | MAA_WS_FEATURE_PROTECTED_CONTENT;
    const auto methods = MaaWSManagerGetAvailableMethods();
    MaaWSMethodCapabilities caps {sizeof(MaaWSMethodCapabilities)};
    MaaWSError error {sizeof(MaaWSError)};
    if (!MaaWSGetMethodCapabilities(method, &caps, &error)) return false;
    std::printf("capabilities available_methods=0x%llx method=%llu available=%u scopes=%u flags=0x%x\n",
        static_cast<unsigned long long>(methods), static_cast<unsigned long long>(caps.method),
        caps.available, caps.scopes, caps.flags);
    return info.abi_version == abi && info.features == features &&
        (features & required) == required && (methods & method) && caps.method == method && caps.available;
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wp, lp);
    PAINTSTRUCT paint {};
    const auto dc = BeginPaint(hwnd, &paint);
    RECT area {};
    GetClientRect(hwnd, &area);
    const auto color = static_cast<COLORREF>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    const auto brush = CreateSolidBrush(color);
    if (brush) { FillRect(dc, &area, brush); DeleteObject(brush); }
    EndPaint(hwnd, &paint);
    return 0;
}

struct Window {
    HWND handle = nullptr;
    ~Window() { if (handle) DestroyWindow(handle); }
};
void color_window(HWND hwnd, COLORREF color) {
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, color);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
}
HWND show_window(HINSTANCE instance, int x, int y, int w, int h, COLORREF color, const wchar_t* title) {
    const auto hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, window_class, title,
        WS_POPUP, x, y, w, h, nullptr, nullptr, instance, nullptr);
    if (hwnd) {
        color_window(hwnd, color);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
    }
    return hwnd;
}
void pump() {
    MSG message {};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

struct Frame {
    MaaWSFrameHandle handle = nullptr;
    ~Frame() { if (handle) MaaWSFrameDestroy(handle); }
    Frame() = default;
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;
};
struct Manager {
    MaaWSManagerHandle handle = nullptr;
    ~Manager() { if (handle) MaaWSManagerDestroy(handle); }
};

void report_error(MaaWSManagerHandle manager, const char* at) {
    MaaWSError error {sizeof(MaaWSError)};
    if (MaaWSManagerGetLastError(manager, &error))
        std::fprintf(stderr, "%s: code=%u, native=%lld, %s\n", at, error.code,
            static_cast<long long>(error.native_code), error.message);
}

bool check_frame(MaaWSFrameHandle frame, HWND target, const char* label,
                 MaaWSFrameSampleInfo& sample, MaaWSImageView& image) {
    MaaWSFrameInfo source {sizeof(MaaWSFrameInfo)};
    sample = {sizeof(MaaWSFrameSampleInfo)};
    image = {sizeof(MaaWSImageView)};
    if (!MaaWSFrameGetImage(frame, &image) || !MaaWSFrameGetInfo(frame, &source) ||
        !MaaWSFrameGetSampleInfo(frame, &sample)) return false;
    std::printf("frame=%s width=%u height=%u channels=%u step=%llu bytes=%llu method=%llu flags=0x%x sample=%llu session=%llu "
                "sampled_at_ns=%llu delivered_at_ns=%llu native_sampled_at_ns=%llu native_clock=%u protected_content_status=%u\n",
        label, image.width, image.height, image.channels, static_cast<unsigned long long>(image.step),
        static_cast<unsigned long long>(image.data_size), static_cast<unsigned long long>(source.method), sample.flags,
        static_cast<unsigned long long>(sample.sample_id), static_cast<unsigned long long>(sample.session_id),
        static_cast<unsigned long long>(sample.sampled_at_ns), static_cast<unsigned long long>(sample.delivered_at_ns),
        static_cast<unsigned long long>(sample.native_sampled_at_ns), sample.native_clock, sample.protected_content_status);
    if (sample.reserved2 || (sample.protected_content_status != MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED &&
        sample.protected_content_status != MAA_WS_PROTECTED_CONTENT_MASKED)) return false;
    if (sample.reserved || sample.native_clock != (sample.native_sampled_at_ns
        ? MAA_WS_NATIVE_CLOCK_WINDOWS_QPC : MAA_WS_NATIVE_CLOCK_UNKNOWN)) return false;
    if (!image.data || image.width != width || image.height != height || image.channels != 3 ||
        image.step != width * 3 || image.data_size != width * height * 3 ||
        source.native_id != reinterpret_cast<uintptr_t>(target) || source.process_id != GetCurrentProcessId() ||
        source.method != method || source.pixel_width != width || source.pixel_height != height ||
        !sample.sample_id || !sample.session_id || !sample.sampled_at_ns) return false;
    return true;
}

bool pixels_match(const MaaWSImageView& image, const unsigned char (&color)[3]) {
    for (uint64_t i = 0; i < image.data_size; i += 3)
        if (std::memcmp(image.data + i, color, 3) != 0) return false;
    return true;
}

// Sample identity and pixels are invariant in both paths. Delivery is stamped
// only by the Manager; direct backend frames must still have a zero stamp.
bool check_replay(const MaaWSFrameSampleInfo& fresh, const MaaWSImageView& fresh_view,
                  const MaaWSFrameSampleInfo& replay, const MaaWSImageView& replay_view, bool manager_delivery) {
    return fresh.flags == MAA_WS_SAMPLE_NEW && replay.flags == MAA_WS_SAMPLE_REUSED &&
        replay.sample_id == fresh.sample_id && replay.session_id == fresh.session_id &&
        replay.sampled_at_ns == fresh.sampled_at_ns && replay.native_sampled_at_ns == fresh.native_sampled_at_ns &&
        replay.native_clock == fresh.native_clock && replay.protected_content_status == fresh.protected_content_status &&
        replay.reserved == fresh.reserved && replay.reserved2 == fresh.reserved2 &&
        (manager_delivery ? fresh.delivered_at_ns >= fresh.sampled_at_ns && replay.delivered_at_ns > fresh.delivered_at_ns
                          : fresh.delivered_at_ns == 0 && replay.delivered_at_ns == 0) &&
        replay_view.data != fresh_view.data && replay_view.data_size == fresh_view.data_size &&
        std::memcmp(replay_view.data, fresh_view.data, static_cast<size_t>(replay_view.data_size)) == 0;
}

// The window owner keeps pumping while the consumer uses only exported C APIs.
int exercise(HWND target, std::promise<void>& first_ready, std::future<void> painted, bool natural_replay) {
    MaaWSCaptureOptions options {};
    options.struct_size = sizeof(options);
    options.target.struct_size = sizeof(options.target);
    options.target.type = MAA_WS_TARGET_WINDOW;
    options.target.platform = MAA_WS_PLATFORM_WINDOWS;
    options.target.window_id = reinterpret_cast<uintptr_t>(target);
    options.target.process_id = GetCurrentProcessId();
    options.methods = method;
    auto& policy = options.policy;
    policy.flags = MAA_WS_POLICY_DXGI_CACHE;
    // Permit the native two-second timeout to complete before the operation deadline.
    policy.connect_timeout_ns = policy.first_frame_timeout_ns = policy.capture_timeout_ns = 5'000'000'000ULL;
    MaaWSError error {sizeof(MaaWSError)};
    auto start = Clock::now();
    Manager manager {MaaWSManagerCreate(&options, &error)};
    log_stage("manager_create", start);
    if (!manager.handle) {
        std::fprintf(stderr, "DXGI manager creation: code=%u, %s\n", error.code, error.message);
        return 3;
    }
    const auto destroy_manager = [&] {
        const auto begin = Clock::now();
        MaaWSManagerDestroy(manager.handle);
        manager.handle = nullptr;
        log_stage("manager_destroy", begin);
    };
    const auto capture = [&](Frame& frame, const char* stage, int attempt = 1) {
        const auto begin = Clock::now();
        const auto ok = MaaWSManagerScreencap(manager.handle, &frame.handle);
        log_stage(stage, begin, attempt);
        if (!ok) report_error(manager.handle, stage);
        return ok;
    };
    start = Clock::now();
    const auto connected = MaaWSManagerConnect(manager.handle);
    log_stage("manager_connect", start);
    if (!connected) { report_error(manager.handle, "DXGI connect"); return 4; }
    Frame first;
    if (!capture(first, "connect_pending")) return 5;
    MaaWSFrameSampleInfo first_sample {};
    MaaWSImageView first_view {};
    if (!check_frame(first.handle, target, "connect_pending", first_sample, first_view) || !pixels_match(first_view, first_bgr) ||
        first_sample.flags != (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING) ||
        first_sample.delivered_at_ns < first_sample.sampled_at_ns) return 6;

    // The consumer asks the owner to repaint only after the first frame is checked.
    start = Clock::now();
    first_ready.set_value();
    const auto repaint = painted.wait_for(3s);
    log_stage("repaint_wait", start);
    if (repaint != std::future_status::ready) return 7;
    Frame fresh;
    MaaWSFrameSampleInfo fresh_sample {};
    MaaWSImageView fresh_view {};
    bool blue_seen = false;
    for (int i = 0; i < 3; ++i) {
        Frame candidate;
        if (!capture(candidate, "normal_new", i + 1)) return 7;
        if (!check_frame(candidate.handle, target, "normal_new", fresh_sample, fresh_view) || fresh_sample.flags != MAA_WS_SAMPLE_NEW ||
            fresh_sample.sample_id <= first_sample.sample_id || fresh_sample.session_id != first_sample.session_id ||
            fresh_sample.delivered_at_ns < fresh_sample.sampled_at_ns) return 8;
        if (pixels_match(fresh_view, new_bgr)) {
            if (fresh_sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC || !fresh_sample.native_sampled_at_ns) {
                std::fputs("DXGI repaint did not report a native present time.\n", stderr);
                return 8;
            }
            std::swap(fresh.handle, candidate.handle);
            blue_seen = true;
            break;
        }
        // DXGI may still hold one previous desktop update when the repaint happens.
        if (!pixels_match(fresh_view, first_bgr)) return 8;
    }
    if (!blue_seen) { std::fputs("Repaint was not observed as a new DXGI sample.\n", stderr); return 8; }

    if (!natural_replay) {
        // Do not overlap duplication sessions for the same monitor/adapter.
        destroy_manager();
        start = Clock::now();
        const bool retained = pixels_match(first_view, first_bgr) && pixels_match(fresh_view, new_bgr);
        log_stage("manager_retained_frames", start);
        return retained ? 0 : 12;
    }
    for (int i = 0; i < 4; ++i) {
        // Let repaint, foreground changes and pending compositor updates settle.
        start = Clock::now();
        std::this_thread::sleep_for(500ms);
        log_stage("static_settle", start, i + 1);
        Frame next;
        if (!capture(next, "static_window", i + 1)) return 9;
        MaaWSFrameSampleInfo sample {};
        MaaWSImageView image {};
        if (!check_frame(next.handle, target, "static_window", sample, image) || !pixels_match(image, new_bgr)) return 10;
        if (sample.flags == MAA_WS_SAMPLE_REUSED) {
            if (!check_replay(fresh_sample, fresh_view, sample, image, true)) return 11;
            destroy_manager();
            start = Clock::now();
            const bool retained = pixels_match(image, new_bgr) && pixels_match(fresh_view, new_bgr) && pixels_match(first_view, first_bgr);
            log_stage("manager_retained_frames", start);
            if (!retained) return 12;
            std::puts("natural_replay=verified; retained frames remain readable after manager destruction.");
            return 0;
        }
        if (sample.flags != MAA_WS_SAMPLE_NEW || sample.session_id != fresh_sample.session_id ||
            sample.sample_id <= fresh_sample.sample_id || sample.delivered_at_ns < sample.sampled_at_ns) return 10;
        // Move ownership of the newest sample without invalidating its view.
        std::swap(fresh.handle, next.handle);
        fresh_sample = sample;
        fresh_view = image;
    }
    destroy_manager();
    std::puts("natural_replay=not_observed; DXGI kept reporting desktop updates.");
    return 77;
}

int controlled_replay(HWND target) {
    auto start = Clock::now();
    struct Backend : mws::DesktopDupWindowScreencap {
        explicit Backend(mws::CaptureTarget target) : DesktopDupWindowScreencap(std::move(target), true) {}
        bool timeout = false;
        std::optional<mws::Image> capture_image() override {
            if (!timeout) return DesktopDupWindowScreencap::capture_image();
            error_ = mws::capture_error(MAA_WS_TIMEOUT, MAA_WS_STAGE_CAPTURE,
                "Injected DXGI no-update timeout", method, DXGI_ERROR_WAIT_TIMEOUT, "HRESULT");
            return {};
        }
    } backend(mws::CaptureTarget::window(reinterpret_cast<uintptr_t>(target), MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId()));
    log_stage("controlled_create", start);
    start = Clock::now();
    auto fresh = backend.screencap();
    log_stage("controlled_seed_real_dxgi", start);
    if (!fresh) { std::fprintf(stderr, "Controlled replay seed: %s\n", backend.last_error().message); return 13; }
    MaaWSFrameSampleInfo fresh_sample {}, replay_sample {};
    MaaWSImageView fresh_view {}, replay_view {};
    if (!check_frame(&*fresh, target, "controlled_seed_real_dxgi", fresh_sample, fresh_view) ||
        !pixels_match(fresh_view, new_bgr) || fresh_sample.flags != MAA_WS_SAMPLE_NEW) return 13;

    backend.timeout = true;
    start = Clock::now();
    auto replay = backend.screencap();
    log_stage("controlled_timeout_injected", start);
    if (!replay) { std::fprintf(stderr, "Controlled replay: %s\n", backend.last_error().message); return 14; }
    if (!check_frame(&*replay, target, "controlled_timeout_injected", replay_sample, replay_view) ||
        !check_replay(fresh_sample, fresh_view, replay_sample, replay_view, false) || !pixels_match(replay_view, new_bgr)) return 14;
    start = Clock::now();
    backend.inactive();
    log_stage("controlled_inactive", start);
    start = Clock::now();
    const bool retained = pixels_match(replay_view, new_bgr) && pixels_match(fresh_view, new_bgr);
    log_stage("controlled_retained_frames", start);
    if (!retained) return 14;
    std::puts("controlled_replay=verified; real DXGI seed and injected no-update result.");
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    bool natural_replay = false;
    const wchar_t* expected_dll = nullptr;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg = argv[i];
        if (arg == L"--natural-replay" && !natural_replay) natural_replay = true;
        else if (arg == L"--expect-dll" && !expected_dll && i + 1 < argc) expected_dll = argv[++i];
        else return 64;
    }
    auto start = Clock::now();
    if (!report_runtime(expected_dll)) {
        std::fputs("ROI runtime or method capability check failed.\n", stderr);
        return 15;
    }
    log_stage("runtime_check", start);
    std::fflush(stdout);
    start = Clock::now();
    const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) { std::puts("skip=input_desktop_unavailable"); return 77; }
    CloseDesktop(desktop);
    const auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!dpi) { std::puts("skip=dpi_context_unavailable"); return 77; }
    struct Dpi { DPI_AWARENESS_CONTEXT previous; ~Dpi() { SetThreadDpiAwarenessContext(previous); } } restore{dpi};
    MONITORINFO monitor {sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor) ||
        monitor.rcWork.right - monitor.rcWork.left < 340 || monitor.rcWork.bottom - monitor.rcWork.top < 160) {
        std::puts("skip=primary_work_area_unavailable");
        return 77;
    }
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls {};
    cls.hInstance = instance;
    cls.lpfnWndProc = window_proc;
    cls.lpszClassName = window_class;
    if (!RegisterClassW(&cls)) return 2;
    struct WindowClass { HINSTANCE instance; ~WindowClass() { UnregisterClassW(window_class, instance); } } unregister{instance};
    const int x = monitor.rcWork.left + 20, y = monitor.rcWork.top + 20;
    Window background{show_window(instance, x, y, 300, 120, RGB(0,255,0), L"DXGI ROI background")};
    Window target{show_window(instance, x + 50, y + 20, width, height, RGB(255,0,0), L"DXGI ROI target")};
    if (!background.handle || !target.handle) return 2;
    pump();
    log_stage("fixture_setup", start);
    std::promise<void> first_ready, painted;
    auto ready = first_ready.get_future();
    auto result = std::async(std::launch::async, exercise, target.handle, std::ref(first_ready), painted.get_future(), natural_replay);
    bool blue = false;
    while (result.wait_for(0ms) != std::future_status::ready) {
        pump();
        if (!blue && ready.wait_for(0ms) == std::future_status::ready) {
            start = Clock::now();
            color_window(target.handle, RGB(0,0,255));
            log_stage("fixture_repaint", start);
            blue = true;
            painted.set_value();
        }
        std::this_thread::sleep_for(8ms);
    }
    const auto code = result.get();
    if (code || natural_replay) return code;
    auto replay = std::async(std::launch::async, controlled_replay, target.handle);
    while (replay.wait_for(0ms) != std::future_status::ready) {
        pump();
        std::this_thread::sleep_for(8ms);
    }
    return replay.get();
}
