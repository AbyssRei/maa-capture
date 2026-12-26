// Opt-in test: capture only a window owned by this process; never save its pixels.
#include "maa-capture/Windows/FramePoolScreencap.h"
#include <roapi.h>
#include <dispatcherqueue.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <string_view>
#include <thread>

using namespace mws;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {
// Read-only MSVC test seam. The real WinRT callback is the only writer of this flag.
struct ClosedFlag {
    using Member = std::shared_ptr<std::atomic_bool> FramePoolScreencap::*;
    friend Member member(ClosedFlag);
};
struct CaptureItem {
    using Member = winrt::Windows::Graphics::Capture::GraphicsCaptureItem FramePoolScreencap::*;
    friend Member member(CaptureItem);
};
template<class Tag, typename Tag::Member Pointer>
struct Reveal { friend typename Tag::Member member(Tag) { return Pointer; } };
template struct Reveal<ClosedFlag, &FramePoolScreencap::source_closed_>;
template struct Reveal<CaptureItem, &FramePoolScreencap::cap_item_>;

const wchar_t window_class[] = L"MwsFramePoolCloseFixture";
constexpr int width = 144, height = 96;
unsigned tick = 0;

LRESULT CALLBACK paint_window(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint {};
        const auto dc = BeginPaint(hwnd, &paint);
        const RECT rect {0, 0, width, height};
        const auto brush = CreateSolidBrush(RGB(175, 63, 23));
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        const auto pulse = CreateSolidBrush(RGB(++tick % 256, 0, 0));
        const RECT pulse_rect {0, 0, 24, 24};
        FillRect(dc, &pulse_rect, pulse); // WGC produces change-driven samples.
        DeleteObject(pulse);
        EndPaint(hwnd, &paint);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void pump(HWND hwnd = nullptr) {
    if (hwnd) { InvalidateRect(hwnd, nullptr, FALSE); UpdateWindow(hwnd); }
    MSG message {};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    std::this_thread::sleep_for(8ms);
}

bool fixture_pixel(const Image& image) {
    if (image.empty() || image.rows != height || image.cols != width || image.channels() != 3) return false;
    const auto* pixel = image.data + (height / 2) * image.step + (width / 2) * 3;
    return pixel[0] >= 21 && pixel[0] <= 25 && pixel[1] >= 61 && pixel[1] <= 65 && pixel[2] >= 173 && pixel[2] <= 177;
}

bool target_gone(const MaaWSError& error) {
    return error.code == MAA_WS_TARGET_CHANGED || error.code == MAA_WS_TARGET_NOT_FOUND;
}

int trial(HINSTANCE instance, bool cache, bool require_closed) {
    struct Window { HWND hwnd; ~Window() { if (hwnd) DestroyWindow(hwnd); } } owned {
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, window_class, L"FramePool close fixture",
            WS_POPUP, 96, 96, width, height, nullptr, nullptr, instance, nullptr)
    };
    if (!owned.hwnd) {
        std::fprintf(stderr, "Could not create an owned test window: %lu\n", GetLastError());
        return 2;
    }
    const HWND hwnd = owned.hwnd;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    pump(hwnd);

    FramePoolScreencap capture(CaptureTarget::window(reinterpret_cast<uintptr_t>(hwnd),
        MAA_WS_PLATFORM_WINDOWS, GetCurrentProcessId()), cache);
    std::optional<CaptureFrame> first;
    // Keep the HWND owner pumping while the capture host waits for its worker.
    for (int attempt = 0; attempt < 2 && !first; ++attempt) {
        auto operation = std::make_shared<CaptureOperation>();
        operation->limit(8'000'000'000ULL);
        capture.set_operation(std::move(operation));
        auto request = std::async(std::launch::async, [&] { return capture.screencap(); });
        while (request.wait_for(0ms) != std::future_status::ready) pump(hwnd);
        first = request.get();
    }
    capture.set_operation({});
    if (!first) {
        const auto error = capture.last_error();
        std::fprintf(stderr, "cache=%d: pre-close capture unavailable: code=%u native=%lld %s\n",
            cache, error.code, static_cast<long long>(error.native_code), error.message);
        return 9;
    }
    if (!fixture_pixel(first->image)) {
        std::fprintf(stderr, "cache=%d: pre-close pixels do not match the owned fixture\n", cache);
        return 3;
    }
    const auto& sample = first->sample;
    std::printf("FramePool cache=%d native_ns=%llu clock=%u\n", cache,
        static_cast<unsigned long long>(sample.native_sampled_at_ns), sample.native_clock);
    if (!sample.native_sampled_at_ns || sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC || sample.reserved) return 3;
    const auto closed = capture.*member(ClosedFlag{});
    const auto item = capture.*member(CaptureItem{});
    if (!item || !closed || closed->load()) {
        std::fprintf(stderr, "cache=%d: invalid pre-close callback state\n", cache);
        return 4;
    }
    const auto observed = std::make_shared<std::atomic_bool>(false);
    const auto token = item.Closed([observed](auto&&, auto&&) { observed->store(true); });
    const auto start = Clock::now();
    const bool destroyed = DestroyWindow(hwnd) != FALSE;
    if (destroyed) owned.hwnd = nullptr;
    while (destroyed && (!closed->load() || !observed->load()) && Clock::now() - start < 3s) pump();
    const bool close_before_poll = closed->load();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    if (!destroyed) { item.Closed(token); return 5; }

    const bool pending = capture.validate_pending_frame(*first);
    const auto pending_error = capture.last_error();
    const auto ordinary = capture.screencap();
    const auto ordinary_error = capture.last_error();
    // Bypass HWND identity preflight as a separate check. Poll even if the
    // event has not arrived: WinRT may notice closure only on the next call.
    const auto raw = capture.capture_image();
    const auto raw_error = capture.last_error();
    const auto settle_until = Clock::now() + 500ms;
    while (closed->load() != observed->load() && Clock::now() < settle_until) pump();
    const bool callback_observed = closed->load();
    const bool observer_observed = observed->load();
    item.Closed(token);
    capture.inactive();
    const bool valid_first_after_close = fixture_pixel(first->image);
    std::printf("cache=%d destroyed=%d Closed_before_poll=%d backend_Closed=%d observer_Closed=%d wait_ms=%lld pending=%d/%u ordinary=%d/%u raw=%d/%u retained_pixels=%d\n",
        cache, !IsWindow(hwnd), close_before_poll, callback_observed, observer_observed, static_cast<long long>(elapsed),
        pending, pending_error.code, bool(ordinary), ordinary_error.code, bool(raw), raw_error.code, valid_first_after_close);
    if (IsWindow(hwnd) || pending || !target_gone(pending_error) || ordinary || !target_gone(ordinary_error) || !valid_first_after_close) return 6;
    if (raw || !target_gone(raw_error)) {
        std::fprintf(stderr, "cache=%d: native close check: %u %s\n", cache, raw_error.code, raw_error.message);
        return 7;
    }
    if (!callback_observed && observer_observed) {
        std::fputs("Independent Closed observer ran but the backend did not observe it\n", stderr);
        return 8;
    }
    // The normal regression checks frame rejection independent of event delivery.
    if (require_closed && (!close_before_poll || !observer_observed)) return 10;
    return 0;
}
}

namespace {
class Handle {
public:
    explicit Handle(HANDLE handle = nullptr) : handle_(handle) {}
    ~Handle() { if (handle_) CloseHandle(handle_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return handle_; }
private:
    HANDLE handle_;
};

struct Window {
    HWND hwnd;
    ~Window() { if (hwnd) DestroyWindow(hwnd); }
};
HWND create_fixture(HINSTANCE instance, bool normal_window) {
    return CreateWindowExW(normal_window ? 0 : WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, window_class,
        L"FramePool close control", normal_window ? WS_OVERLAPPEDWINDOW : WS_POPUP,
        96, 96, width, height, nullptr, nullptr, instance, nullptr);
}

// The child is the same test executable. The parent reads the exact HWND from
// a pipe it created, never by searching other windows on the desktop.
int run_fixture(HINSTANCE instance, bool normal_window) {
    Window window{create_fixture(instance, normal_window)};
    if (!window.hwnd) return 2;
    ShowWindow(window.hwnd, SW_SHOWNOACTIVATE);
    pump(window.hwnd);
    const auto id = reinterpret_cast<uintptr_t>(window.hwnd);
    DWORD written = 0;
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &id, sizeof(id), &written, nullptr) || written != sizeof(id)) return 2;
    const auto until = Clock::now() + 20s;
    while (IsWindow(window.hwnd) && Clock::now() < until) pump(window.hwnd);
    if (IsWindow(window.hwnd)) return 3;
    window.hwnd = nullptr;
    // Keep the process alive briefly so closing the HWND is distinct from exiting the process.
    const auto after_close = Clock::now() + 5s;
    while (Clock::now() < after_close) pump();
    return 0;
}

int native_control(HINSTANCE instance, bool cross_process, bool normal_window, bool with_queue,
                   bool pump_after_close, bool poll_after_close, bool require_closed) try {
    using namespace winrt::Windows::Graphics;
    using namespace winrt::Windows::Graphics::Capture;
    using namespace winrt::Windows::Graphics::DirectX;
    Window own{cross_process ? nullptr : create_fixture(instance, normal_window)};
    HWND hwnd = own.hwnd;
    PROCESS_INFORMATION child {};
    struct ChildHandles {
        PROCESS_INFORMATION& child;
        ~ChildHandles() {
            if (child.hProcess) { WaitForSingleObject(child.hProcess, 8000); CloseHandle(child.hProcess); }
            if (child.hThread) CloseHandle(child.hThread);
        }
    } child_handles{child};
    if (cross_process) {
        SECURITY_ATTRIBUTES inheritable{sizeof(inheritable), nullptr, TRUE};
        HANDLE reader = nullptr, writer = nullptr;
        if (!CreatePipe(&reader, &writer, &inheritable, 0)) return 2;
        Handle read_pipe{reader};
        // Limit inheritance to the pipe; do not pass ambient process handles.
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
        if (!attributes) { CloseHandle(writer); return 2; }
        const bool initialized = InitializeProcThreadAttributeList(attributes, 1, 0, &bytes) != FALSE;
        const bool configured = initialized && UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            &writer, sizeof(writer), nullptr, nullptr);
        wchar_t executable[32768] {};
        const auto count = GetModuleFileNameW(nullptr, executable, DWORD(std::size(executable)));
        auto command = std::wstring(L"\"") + executable + L"\" --fixture" + (normal_window ? L" --normal" : L"");
        STARTUPINFOEXW startup {};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = writer;
        startup.lpAttributeList = attributes;
        const bool started = configured && count && count < std::size(executable) &&
            CreateProcessW(executable, command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                nullptr, nullptr, &startup.StartupInfo, &child);
        if (initialized) DeleteProcThreadAttributeList(attributes);
        HeapFree(GetProcessHeap(), 0, attributes);
        CloseHandle(writer);
        if (!started) { std::fprintf(stderr, "Could not start owned fixture: %lu\n", GetLastError()); return 2; }
        const auto deadline = Clock::now() + 4s;
        uintptr_t id = 0;
        DWORD available = 0, received = 0;
        while (Clock::now() < deadline && PeekNamedPipe(reader, nullptr, 0, nullptr, &available, nullptr) && available < sizeof(id)) pump();
        if (available < sizeof(id) || !ReadFile(reader, &id, sizeof(id), &received, nullptr) || received != sizeof(id)) return 2;
        hwnd = reinterpret_cast<HWND>(id);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != child.dwProcessId) return 2;
    } else if (hwnd) {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        pump(hwnd);
    }
    if (!hwnd) return 2;

    // Same MTA thread, same pump, same free-threaded frame pool in both cases.
    winrt::Windows::System::DispatcherQueueController queue{nullptr};
    if (with_queue) {
        const DispatcherQueueOptions options{sizeof(DispatcherQueueOptions), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE};
        winrt::check_hresult(CreateDispatcherQueueController(options,
            reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(queue))));
    }
    OnScopeLeave([&] {
        if (!queue) return;
        try {
            const auto shutdown = queue.ShutdownQueueAsync();
            const auto deadline = Clock::now() + 2s;
            while (shutdown.Status() == winrt::Windows::Foundation::AsyncStatus::Started && Clock::now() < deadline) pump();
            if (shutdown.Status() != winrt::Windows::Foundation::AsyncStatus::Completed)
                std::fputs("Native control: dispatcher queue shutdown did not complete\n", stderr);
        } catch (const winrt::hresult_error&) { std::fputs("Native control: dispatcher queue shutdown failed\n", stderr); }
    });
    const bool queue_before = bool(winrt::Windows::System::DispatcherQueue::GetForCurrentThread());
    auto factory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    GraphicsCaptureItem item{nullptr};
    winrt::check_hresult(factory->CreateForWindow(hwnd, winrt::guid_of<GraphicsCaptureItem>(), winrt::put_abi(item)));
    auto closed = std::make_shared<std::atomic_bool>(false);
    const auto token = item.Closed([closed](auto&&, auto&&) { closed->store(true); });
    OnScopeLeave([&] { item.Closed(token); });
    winrt::com_ptr<ID3D11Device> device;
    winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, nullptr));
    winrt::com_ptr<IInspectable> interop;
    winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), interop.put()));
    auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(interop.as<Direct3D11::IDirect3DDevice>(),
        DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, item.Size());
    auto session = pool.CreateCaptureSession(item);
    session.StartCapture();
    const bool queue_after = bool(winrt::Windows::System::DispatcherQueue::GetForCurrentThread());
    bool captured = false;
    const auto until_frame = Clock::now() + 3s;
    while (!captured && Clock::now() < until_frame) {
        auto frame = pool.TryGetNextFrame();
        if (frame) { captured = true; frame.Close(); }
        else pump(own.hwnd);
    }
    if (!captured) { std::fputs("Native control: no pre-close frame\n", stderr); return 9; }

    if (cross_process) {
        if (!PostMessageW(hwnd, WM_CLOSE, 0, 0)) return 5;
    } else {
        if (!DestroyWindow(hwnd)) return 5;
        own.hwnd = nullptr;
    }
    const auto until_destroy = Clock::now() + 2s;
    while (IsWindow(hwnd) && Clock::now() < until_destroy) std::this_thread::sleep_for(8ms);
    if (IsWindow(hwnd)) return 5;
    const bool process_alive = !cross_process || WaitForSingleObject(child.hProcess, 0) == WAIT_TIMEOUT;
    int after = 0;
    HRESULT poll_error = S_OK;
    const auto until_event = Clock::now() + 3s;
    while (!closed->load() && Clock::now() < until_event) {
        if (poll_after_close) {
            try {
                auto frame = pool.TryGetNextFrame();
                if (frame) { ++after; frame.Close(); }
            } catch (const winrt::hresult_error& error) { poll_error = error.code(); break; }
        }
        if (pump_after_close) pump(); else std::this_thread::sleep_for(8ms);
    }
    const bool got_event = closed->load();
    // A same-session rescue distinguishes a delayed notification from one the
    // runtime never produced. Do not poll the frame pool during this phase.
    if (!pump_after_close && !got_event) {
        const auto resume_until = Clock::now() + 1s;
        while (!closed->load() && Clock::now() < resume_until) pump();
    }
    std::printf("native cross_process=%d normal=%d dispatcher=%d queue_before=%d queue_after=%d pump=%d poll=%d initial_frame=%d destroyed=1 process_alive=%d Closed=%d Closed_after_pump=%d frames_after_destroy=%d poll_hr=0x%08lX\n",
        cross_process, normal_window, with_queue, queue_before, queue_after, pump_after_close, poll_after_close, captured,
        process_alive, got_event, closed->load(), after, static_cast<unsigned long>(poll_error));
    session.Close();
    pool.Close();
    if (!process_alive) return 5;
    return require_closed && !got_event ? 10 : 0;
} catch (const winrt::hresult_error& error) {
    std::fprintf(stderr, "Native control failed: 0x%08lX\n", static_cast<unsigned long>(error.code().value));
    return 9;
}
}

int main(int argc, char** argv) {
    bool require_closed = false, native = false, fixture = false, cross_process = false, normal_window = false, with_queue = false;
    bool pump_after_close = true, poll_after_close = true;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--require-closed") require_closed = true;
        else if (arg == "--native") native = true;
        else if (arg == "--fixture") fixture = true;
        else if (arg == "--cross-process") cross_process = true;
        else if (arg == "--normal") normal_window = true;
        else if (arg == "--dispatcher") with_queue = true;
        else if (arg == "--no-pump") pump_after_close = false;
        else if (arg == "--no-poll") poll_after_close = false;
        else return 64;
    }
    if ((fixture && (native || require_closed)) ||
        (!native && (cross_process || with_queue || !pump_after_close || !poll_after_close || (!fixture && normal_window)))) return 64;
    const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) {
        std::fprintf(stderr, "An interactive desktop is unavailable: %lu\n", GetLastError());
        return 77;
    }
    CloseDesktop(desktop);
    const auto apartment = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(apartment)) return 77;
    struct Apartment { ~Apartment() { RoUninitialize(); } } apartment_guard;
    const auto prior_dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!prior_dpi) return 77;
    OnScopeLeave([&] { SetThreadDpiAwarenessContext(prior_dpi); });
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls {};
    cls.hInstance = instance;
    cls.lpfnWndProc = paint_window;
    cls.lpszClassName = window_class;
    if (!RegisterClassW(&cls)) return 2;
    OnScopeLeave([&] { UnregisterClassW(window_class, instance); });
    if (fixture) return run_fixture(instance, normal_window);
    if (native) return native_control(instance, cross_process, normal_window, with_queue, pump_after_close, poll_after_close, require_closed);
    int result = 0;
    for (bool cache : {false, true}) {
        const int code = trial(instance, cache, require_closed);
        if (code != 0 && (result == 0 || result == 77)) result = code;
    }
    return result;
}
