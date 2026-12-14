// Opt-in real DXGI test. Check only pixels of its own windows; do not save images.
#include "maa-capture/MaaWSCustomScreencap.h"
#include "maa-capture/Windows/DesktopDupWindowScreencap.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <future>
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
    std::printf("%s: %ux%u step=%llu bytes=%llu flags=0x%x sample=%llu session=%llu native_ns=%llu clock=%u\n", label,
        image.width, image.height, static_cast<unsigned long long>(image.step),
        static_cast<unsigned long long>(image.data_size), sample.flags,
        static_cast<unsigned long long>(sample.sample_id), static_cast<unsigned long long>(sample.session_id),
        static_cast<unsigned long long>(sample.native_sampled_at_ns), sample.native_clock);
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
    MaaWSAdvancedCapturePolicy policy {};
    policy.struct_size = sizeof(policy);
    policy.flags = MAA_WS_POLICY_DXGI_CACHE;
    // Permit the native two-second timeout to complete before the operation deadline.
    policy.connect_timeout_ns = policy.first_frame_timeout_ns = policy.capture_timeout_ns = 5'000'000'000ULL;
    MaaWSError error {sizeof(MaaWSError)};
    Manager manager {MaaWSManagerCreateAdvanced(&options, &policy, &error)};
    if (!manager.handle) {
        std::fprintf(stderr, "DXGI manager creation: code=%u, %s\n", error.code, error.message);
        return 3;
    }
    if (!MaaWSManagerConnect(manager.handle)) { report_error(manager.handle, "DXGI connect"); return 4; }
    Frame first;
    if (!MaaWSManagerScreencap(manager.handle, &first.handle)) { report_error(manager.handle, "first frame"); return 5; }
    MaaWSFrameSampleInfo first_sample {};
    MaaWSImageView first_view {};
    if (!check_frame(first.handle, target, "connect pending", first_sample, first_view) || !pixels_match(first_view, first_bgr) ||
        first_sample.flags != (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING) ||
        first_sample.delivered_at_ns < first_sample.sampled_at_ns) return 6;

    // The consumer asks the owner to repaint only after the first frame is checked.
    first_ready.set_value();
    if (painted.wait_for(3s) != std::future_status::ready) return 7;
    Frame fresh;
    MaaWSFrameSampleInfo fresh_sample {};
    MaaWSImageView fresh_view {};
    bool blue_seen = false;
    for (int i = 0; i < 3; ++i) {
        Frame candidate;
        if (!MaaWSManagerScreencap(manager.handle, &candidate.handle)) { report_error(manager.handle, "new frame"); return 7; }
        if (!check_frame(candidate.handle, target, "normal new", fresh_sample, fresh_view) || fresh_sample.flags != MAA_WS_SAMPLE_NEW ||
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
        MaaWSManagerDestroy(manager.handle);
        manager.handle = nullptr;
        if (!pixels_match(first_view, first_bgr) || !pixels_match(fresh_view, new_bgr)) return 12;
        return 0;
    }
    for (int i = 0; i < 4; ++i) {
        // Let repaint, foreground changes and pending compositor updates settle.
        std::this_thread::sleep_for(500ms);
        Frame next;
        const auto start = std::chrono::steady_clock::now();
        if (!MaaWSManagerScreencap(manager.handle, &next.handle)) { report_error(manager.handle, "static-window capture"); return 9; }
        const auto wait_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        MaaWSFrameSampleInfo sample {};
        MaaWSImageView image {};
        if (!check_frame(next.handle, target, "static window", sample, image) || !pixels_match(image, new_bgr)) return 10;
        if (sample.flags == MAA_WS_SAMPLE_REUSED) {
            if (sample.sample_id != fresh_sample.sample_id || sample.session_id != fresh_sample.session_id ||
                sample.sampled_at_ns != fresh_sample.sampled_at_ns || sample.delivered_at_ns <= fresh_sample.delivered_at_ns ||
                sample.native_sampled_at_ns != fresh_sample.native_sampled_at_ns || sample.native_clock != fresh_sample.native_clock ||
                std::memcmp(image.data, fresh_view.data, static_cast<size_t>(image.data_size)) != 0) return 11;
            MaaWSManagerDestroy(manager.handle);
            manager.handle = nullptr;
            if (!pixels_match(image, new_bgr) || !pixels_match(fresh_view, new_bgr) || !pixels_match(first_view, first_bgr)) return 12;
            std::printf("Timeout replay verified after %lld ms; retained frames remain readable after manager destruction.\n",
                static_cast<long long>(wait_ms));
            return 0;
        }
        if (sample.flags != MAA_WS_SAMPLE_NEW || sample.session_id != fresh_sample.session_id ||
            sample.sample_id <= fresh_sample.sample_id) return 10;
        // Move ownership of the newest sample without invalidating its view.
        std::swap(fresh.handle, next.handle);
        fresh_sample = sample;
        fresh_view = image;
    }
    std::fputs("No REUSED frame observed; DXGI kept reporting desktop updates.\n", stderr);
    return 77;
}

int controlled_replay(HWND target) {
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
    auto fresh = backend.screencap();
    if (!fresh) { std::fprintf(stderr, "Controlled replay seed: %s\n", backend.last_error().message); return 13; }
    MaaWSFrameSampleInfo fresh_sample {}, replay_sample {};
    MaaWSImageView fresh_view {}, replay_view {};
    if (!check_frame(&*fresh, target, "controlled replay seed (real DXGI)", fresh_sample, fresh_view) ||
        !pixels_match(fresh_view, new_bgr) || fresh_sample.flags != MAA_WS_SAMPLE_NEW) return 13;

    backend.timeout = true;
    auto replay = backend.screencap();
    if (!replay) { std::fprintf(stderr, "Controlled replay: %s\n", backend.last_error().message); return 14; }
    if (!check_frame(&*replay, target, "controlled replay (timeout injected)", replay_sample, replay_view) ||
        replay_sample.flags != MAA_WS_SAMPLE_REUSED || replay_sample.sample_id != fresh_sample.sample_id ||
        replay_sample.session_id != fresh_sample.session_id || replay_sample.sampled_at_ns != fresh_sample.sampled_at_ns ||
        replay_sample.native_sampled_at_ns != fresh_sample.native_sampled_at_ns || replay_sample.native_clock != fresh_sample.native_clock ||
        replay_view.data == fresh_view.data || !pixels_match(replay_view, new_bgr)) return 14;
    backend.inactive();
    if (!pixels_match(replay_view, new_bgr) || !pixels_match(fresh_view, new_bgr)) return 14;
    std::puts("Production replay verified with a real DXGI seed and an injected no-update result.");
    return 0;
}
}

int main(int argc, char** argv) {
    const bool natural_replay = argc == 2 && std::string_view(argv[1]) == "--natural-replay";
    if (argc != 1 && !natural_replay) return 64;
    const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) return 77;
    CloseDesktop(desktop);
    const auto dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!dpi) return 77;
    struct Dpi { DPI_AWARENESS_CONTEXT previous; ~Dpi() { SetThreadDpiAwarenessContext(previous); } } restore{dpi};
    MONITORINFO monitor {sizeof(MONITORINFO)};
    if (!GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor) ||
        monitor.rcWork.right - monitor.rcWork.left < 340 || monitor.rcWork.bottom - monitor.rcWork.top < 160) return 77;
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
    std::promise<void> first_ready, painted;
    auto ready = first_ready.get_future();
    auto result = std::async(std::launch::async, exercise, target.handle, std::ref(first_ready), painted.get_future(), natural_replay);
    bool blue = false;
    while (result.wait_for(0ms) != std::future_status::ready) {
        pump();
        if (!blue && ready.wait_for(0ms) == std::future_status::ready) {
            color_window(target.handle, RGB(0,0,255));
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
