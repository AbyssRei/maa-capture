// Execute production worker, setup, capture and cleanup with native API substitutes.
#include "maa-capture/Windows/SafeDXGI.hpp"
#include "maa-capture/CaptureControl.hpp"
#include "../source/Windows/NativeSampleClock.hpp"
#include "maa-capture/Logger.h"
#include <dwmapi.h>
#include <roapi.h>
#include <climits>
#include <condition_variable>
#include <future>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

using mws::CaptureFrame;
using mws::CaptureOperation;
using mws::Image;
using mws::capture_error;
using mws::bgra_to_bgr;
using mws::capture_clock_ns;

namespace mws {
struct CaptureCancellationTestAccess {
    static void arm(CaptureOperation& op) {
        op.epoch = 2;
        op.cancellation = std::make_shared<CaptureCancellation>();
        op.cancellation->state_.store(op.epoch);
    }
};
}
namespace {
enum class Input { valid, no_window, no_surface, surface_throws, surface_unexpected, surface_qi, texture_qi, null_texture,
                   staging, map_denied, bad_mapping, client, origin_without_error, fallback, both_bounds,
                   dwm_only, empty_client, invalid_bounds, extreme_origin, timestamp_throws, timestamp_denied,
                   timestamp_device_removed, content_size_throws,
                   wake_event, ro_init, dpi_init, device_create, activation, item_interop, create_item, closed_handler,
                   item_size, create_pool, arrived_handler, create_session, start_capture,
                   target_closed, closed_no_frame, closed_during_map, closed_during_publication, no_update, device_removed };
using Event = std::function<void()>;
struct State {
    Input input;
    int maps = 0, unmaps = 0, fallback = 0, allocations = 0;
    unsigned char pixel[4] {9, 27, 81, 255};
    bool saw_no_frame = false, layout_during_replay = false;
    int close_on_bounds_check = 0, bounds_checks = 0;
    int ro_started = 0, ro_ended = 0, dpi_set = 0, dpi_restored = 0, factory_clears = 0;
    int created_devices = 0, released_devices = 0, released_contexts = 0, creations = 0, acquired_frames = 0;
    int width = 1, polls = 0;
    int drain_fixture = -1, discarded_frames = 0;
    std::optional<int64_t> native_ticks;
    uint64_t native_now_ns = 0;
    bool close_fails = false, queued_frame = false;
    std::atomic<DWORD>* worker_id = nullptr;
    Event closed, arrived, on_wait;
    uint64_t wait_elapsed = 0;
    bool delay_budget_read = false;
    uint64_t setup_delay_ns = 0;
    int waits = 0;
    std::string teardown;
} state;
thread_local DWORD native_error = ERROR_BUSY;
thread_local auto dpi_context = DPI_AWARENESS_CONTEXT_UNAWARE;
thread_local bool on_worker = false;

// Advance only the no-frame wait; the worker still uses its real idle timer and thread.
template<class Clock, class Duration>
auto poll_elapsed(const std::chrono::time_point<Clock, Duration>& start) {
    return state.saw_no_frame ? std::chrono::milliseconds(2000) : mws::duration_since(start);
}

struct NativeError {
    HRESULT value;
    HRESULT code() const { return value; }
    const char* message() const { return "injected HRESULT"; }
};
struct Texture {
    void GetDesc(D3D11_TEXTURE2D_DESC* out) { *out = {}; out->Width = state.width; out->Height = 1; }
    void AddRef() {}
    void Release() {}
};
struct Context {
    void CopyResource(Texture*, Texture*) {}
    HRESULT Map(Texture*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
        ++state.maps;
        if (state.input == Input::map_denied) return E_ACCESSDENIED;
        *out = {state.pixel, state.input == Input::bad_mapping ? 3u : 4u, 0};
        if (state.input == Input::closed_during_map && state.closed) state.closed();
        return S_OK;
    }
    void Unmap(Texture*, UINT) { ++state.unmaps; }
    void Release() {
        if (state.maps != state.unmaps && state.input == Input::closed_during_map) state.teardown += '!';
        ++state.released_contexts;
    }
};
struct Device {
    Texture staging;
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC*, const void*, Texture** out) {
        ++state.allocations;
        if (state.input == Input::staging) return E_OUTOFMEMORY;
        *out = &staging;
        return S_OK;
    }
    HRESULT GetDeviceRemovedReason() const {
        return state.input == Input::device_removed ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
    }
    void Release() { ++state.released_devices; }
};
HRESULT create_device(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
                      Device** device, D3D_FEATURE_LEVEL*, Context** context) {
    ++state.creations;
    if (state.input == Input::device_create) return E_OUTOFMEMORY;
    static Device d;
    static Context ctx;
    ++state.created_devices;
    *device = &d;
    *context = &ctx;
    return S_OK;
}
struct Access {
    explicit operator bool() const { return state.input != Input::surface_qi; }
    Access* operator->() { return this; }
    HRESULT GetInterface(int, void** result) {
        if (state.input == Input::texture_qi) return E_NOINTERFACE;
        static Texture texture;
        if (state.input != Input::null_texture) *result = &texture;
        return S_OK;
    }
};
struct Surface {
    Surface(std::nullptr_t = nullptr) {}
    explicit operator bool() const { return state.input != Input::no_surface; }
    template <class T> Access try_as() const { return {}; }
    template <class T> Access as() const {
        if (state.input == Input::surface_qi) throw NativeError{E_NOINTERFACE};
        return {};
    }
};
struct FrameSize { int Width, Height; };
struct Frame {
    bool present = false;
    Frame(std::nullptr_t) {}
    explicit Frame(bool value) : present(value) {}
    explicit operator bool() const { return present; }
    void Close() { ++state.discarded_frames; }
    auto Surface() const {
        if (state.input == Input::surface_throws) throw NativeError{E_ACCESSDENIED};
        if (state.input == Input::surface_unexpected) throw NativeError{E_UNEXPECTED};
        return ::Surface{};
    }
    auto SystemRelativeTime() const {
        if (state.input == Input::timestamp_throws) throw NativeError{E_UNEXPECTED};
        if (state.input == Input::timestamp_denied) throw NativeError{E_ACCESSDENIED};
        if (state.input == Input::timestamp_device_removed) throw NativeError{DXGI_ERROR_DEVICE_REMOVED};
        return std::chrono::duration<int64_t, std::ratio<1, 10'000'000>>(state.native_ticks.value_or(state.acquired_frames));
    }
    auto ContentSize() const {
        if (state.input == Input::content_size_throws) throw NativeError{E_FAIL};
        return FrameSize{state.width, 1};
    }
};
BOOL client(HWND, RECT* out) {
    if (state.input == Input::client) { native_error = ERROR_INVALID_WINDOW_HANDLE; return FALSE; }
    *out = {0, 0, state.input == Input::empty_client ? 0 : 1, 1};
    native_error = ERROR_BUSY;
    return TRUE;
}
BOOL screen(HWND, POINT* out) {
    if (state.input == Input::origin_without_error) return FALSE;
    if (state.input == Input::extreme_origin) out->x = LONG_MAX;
    return TRUE;
}
HRESULT dwm_bounds(HWND, DWORD, void* out, DWORD) {
    ++state.bounds_checks;
    if (state.bounds_checks == state.close_on_bounds_check && state.closed) state.closed();
    if (state.layout_during_replay) {
        *static_cast<RECT*>(out) = {-1, 0, 1, 1};
        return S_OK;
    }
    *static_cast<RECT*>(out) = state.input == Input::invalid_bounds ? RECT{} :
        state.input == Input::extreme_origin ? RECT{-1, 0, 1, 1} : RECT{0, 0, 1, 1};
    return state.input == Input::fallback || state.input == Input::both_bounds || state.input == Input::dwm_only ? E_FAIL : S_OK;
}
BOOL fallback_bounds(HWND, RECT* out) {
    ++state.fallback;
    if (state.input == Input::both_bounds) { native_error = ERROR_ACCESS_DENIED; return FALSE; }
    if (state.input == Input::dwm_only) return FALSE;
    *out = {0, 0, 1, 1};
    return TRUE;
}
DWORD read_error() { return native_error; }
void write_error(DWORD code) { native_error = code; }
HANDLE create_wake_event(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL initial, LPCWSTR name) {
    if (state.input == Input::wake_event) {
        write_error(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    return CreateEventW(attributes, manual, initial, name);
}
HRESULT ro_initialize(RO_INIT_TYPE) {
    ++state.ro_started;
    on_worker = true;
    if (state.worker_id) state.worker_id->store(GetCurrentThreadId());
    return state.input == Input::ro_init ? RPC_E_CHANGED_MODE : S_FALSE;
}
void ro_uninitialize() { ++state.ro_ended; }
DPI_AWARENESS_CONTEXT set_dpi(DPI_AWARENESS_CONTEXT dpi) {
    if (!on_worker) return std::exchange(dpi_context, dpi);
    if (dpi == DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 && dpi_context != dpi) {
        ++state.dpi_set;
        if (state.input == Input::dpi_init) { write_error(ERROR_ACCESS_DENIED); return nullptr; }
    } else if (dpi_context != dpi) ++state.dpi_restored;
    return std::exchange(dpi_context, dpi);
}
BOOL valid_window(HWND) { return TRUE; }
BOOL not_iconic(HWND) { return FALSE; }
struct InteropDevice {};
struct Inspectable {
    template<class T> T as() { return {}; }
    void Release() {}
};
HRESULT create_interop_device(IDXGIDevice*, Inspectable** result) {
    static Inspectable device;
    *result = &device;
    return S_OK;
}
struct Token { int value = 0; };
struct Item {
    bool present = false;
    Item(std::nullptr_t = nullptr) {}
    explicit Item(bool value) : present(value) {}
    explicit operator bool() const { return present; }
    FrameSize Size() const { return {state.input == Input::item_size ? 0 : state.width, 1}; }
    template<class F> Token Closed(F callback) {
        if (state.input == Input::closed_handler) throw NativeError{E_FAIL};
        state.closed = [callback] { callback(nullptr, nullptr); };
        return {1};
    }
    void Closed(Token token) noexcept {
        state.teardown += token.value == 1 && state.closed ? 'c' : '!';
        state.closed = {};
    }
};
struct ItemInterop {
    ItemInterop* operator->() { return this; }
    HRESULT CreateForWindow(HWND, int, Item* out) {
        if (state.input == Input::create_item) return E_ACCESSDENIED;
        *out = Item{true};
        return S_OK;
    }
};
struct ActivationFactory {
    template<class T> ItemInterop as() {
        if (state.input == Input::item_interop) throw NativeError{E_NOINTERFACE};
        return {};
    }
};
struct Session {
    bool present = false;
    Session(std::nullptr_t = nullptr) {}
    explicit Session(bool value) : present(value) {}
    explicit operator bool() const { return present; }
    void StartCapture() {
        if (state.input == Input::start_capture) throw NativeError{E_ACCESSDENIED};
    }
    void Close() {
        state.teardown += 's';
        if (state.close_fails) throw NativeError{E_UNEXPECTED};
    }
};
struct Pool {
    bool present = false, draining = true;
    FrameSize size {};
    Pool(std::nullptr_t = nullptr) {}
    explicit Pool(bool value) : present(value) {}
    explicit operator bool() const { return present; }
    template<class Format> static Pool CreateFreeThreaded(InteropDevice, Format, int, FrameSize size) {
        if (state.input == Input::create_pool) throw NativeError{E_FAIL};
        Pool pool{true};
        pool.size = size;
        return pool;
    }
    template<class F> Token FrameArrived(F callback) {
        if (state.input == Input::arrived_handler) throw NativeError{E_OUTOFMEMORY};
        state.arrived = [callback] { callback(nullptr, nullptr); };
        return {2};
    }
    void FrameArrived(Token token) noexcept {
        state.teardown += token.value == 2 && state.arrived ? 'a' : '!';
        state.arrived = {};
    }
    Session CreateCaptureSession(const Item&) {
        if (state.input == Input::create_session) throw NativeError{E_ACCESSDENIED};
        return Session{true};
    }
    Frame TryGetNextFrame() {
        ++state.polls;
        if (state.input == Input::closed_no_frame) {
            if (state.closed) state.closed();
            return Frame{nullptr};
        }
        if (state.input == Input::no_update || state.input == Input::device_removed) {
            state.saw_no_frame = true;
            return Frame{nullptr};
        }
        if (state.drain_fixture >= 0) {
            // A run of queued reads, one empty read, then a new arrival.
            if (state.polls == state.drain_fixture + 1) return Frame{nullptr};
        } else if (!std::exchange(state.queued_frame, false) && std::exchange(draining, !draining)) {
            return Frame{nullptr};
        }
        if (size.Width != state.width) throw NativeError{E_UNEXPECTED};
        ++state.acquired_frames;
        // A Closed callback can run after polling begins but before the frame is returned.
        if (state.input == Input::target_closed && state.closed) state.closed();
        return Frame{true};
    }
    void Close() {
        state.teardown += 'p';
        if (state.close_fails) throw NativeError{E_FAIL};
    }
};
}

namespace ABI::Windows::Graphics::Capture { struct IGraphicsCaptureItem {}; }
namespace Windows::Graphics::DirectX::Direct3D11 { struct IDirect3DDxgiInterfaceAccess {}; }
namespace winrt {
using hresult_error = NativeError;
inline const char* to_string(const char* value) { return value; }
namespace Windows::Graphics {
using SizeInt32 = FrameSize;
namespace Capture {
using Direct3D11CaptureFrame = Frame;
using GraphicsCaptureItem = Item;
using Direct3D11CaptureFramePool = Pool;
using GraphicsCaptureSession = Session;
}
namespace DirectX {
enum class DirectXPixelFormat { B8G8R8A8UIntNormalized };
namespace Direct3D11 { using IDirect3DDevice = InteropDevice; }
}
}
void throw_hresult(HRESULT code) { throw NativeError{code}; }
void check_hresult(HRESULT code) { if (FAILED(code)) throw_hresult(code); }
void clear_factory_cache() { ++state.factory_clears; }
template<class T> ActivationFactory get_activation_factory() {
    if (state.input == Input::activation) throw NativeError{REGDB_E_CLASSNOTREG};
    return {};
}
template<class T> int guid_of() { return 0; }
Item* put_abi(Item& item) { return &item; }
template<class T> struct com_ptr {
    T* value = nullptr;
    com_ptr(std::nullptr_t = nullptr) {}
    com_ptr(const com_ptr& other) : value(other.value) { if (value) value->AddRef(); }
    T* get() const { return value; }
    T* operator->() const {
        if (!value) throw NativeError{E_POINTER}; // Diagnose an unintended null dereference in the probe.
        return value;
    }
    explicit operator bool() const { return value != nullptr; }
    template<class U> auto as() const {
        if constexpr (std::is_same_v<T, Device>) {
            struct Dxgi { IDXGIDevice* get() const { return nullptr; } };
            return Dxgi{};
        } else return value->template as<U>();
    }
    T** put() { *this = nullptr; return &value; }
    void** put_void() { return reinterpret_cast<void**>(put()); }
    com_ptr& operator=(std::nullptr_t) {
        if (auto* old = std::exchange(value, nullptr)) old->Release();
        return *this;
    }
    ~com_ptr() { *this = nullptr; }
};
}

namespace current_probe {
// Only substitute the relative timer and its elapsed clock. Keep the actual
// native time policy, worker, frame lifetime and publication path.
struct NativeWait {
    NativeWait() {
        state.wait_elapsed = state.delay_budget_read ? 5'000'000 : state.setup_delay_ns;
    }
    static uint64_t now() { return state.wait_elapsed; }
    bool pause(uint64_t ticks) const {
        ++state.waits;
        state.wait_elapsed += ticks * 100;
        if (state.on_wait) state.on_wait();
        return true;
    }
};
// Substitute native source lookup, not the base cache/replay or publication logic.
namespace detail {
bool resolve_source(const mws::CaptureTarget&, MaaWSFrameInfo& out, uint64_t&, MaaWSError&) {
    out = {};
    out.target_type = MAA_WS_TARGET_WINDOW;
    out.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    out.pixel_width = state.width;
    out.pixel_height = 1;
    out.layout_before = 1;
    if (state.input == Input::closed_during_publication && state.maps && state.closed) state.closed();
    return true;
}
bool same_source(const MaaWSFrameInfo& a, const MaaWSFrameInfo& b, MaaWSError& error) {
    if (a.layout_before == b.layout_before && a.pixel_width == b.pixel_width && a.pixel_height == b.pixel_height) return true;
    error = capture_error(MAA_WS_LAYOUT_CHANGED, MAA_WS_STAGE_CAPTURE, "Synthetic layout changed");
    return false;
}
}
struct ProbeMinimizeHelper { static bool logically_minimized(HWND) { return false; } };
struct TargetScreencapBase {
    virtual ~TargetScreencapBase() = default;
    virtual std::optional<Image> capture_image() = 0;
    std::optional<CaptureFrame> screencap();
    virtual bool validate_pending_frame(const CaptureFrame&);
    bool validate_window_lifetime() { return true; }
    std::optional<CaptureFrame> sample_frame(bool defer_id);
    void invalidate_cache(const char* reason);
    void invalidate_session() { invalidate_cache("session"); ++capture_session_; }

    std::recursive_mutex capture_mutex_;
    MaaWSError error_ {};
    std::shared_ptr<mws::CaptureOperation> operation_;
    const mws::CaptureTarget target_ = mws::CaptureTarget::window(1, MAA_WS_PLATFORM_WINDOWS);
    const uint64_t method_ = MAA_WS_METHOD_FRAMEPOOL;
    MaaWSFrameInfo source_ {};
    uint64_t process_identity_ = 0, capture_session_ = 1, next_sample_ = 0;
    uint64_t native_sampled_at_ns_ = 0;
    uint32_t protected_content_status_ = MAA_WS_PROTECTED_CONTENT_UNKNOWN;
    uint64_t replay_count_ = 0, invalidation_count_ = 0;
    bool diagnostics_ = false, cache_timeout_ = false;
    std::optional<CaptureFrame> cached_frame_;
};
struct FramePoolScreencap : TargetScreencapBase {
    struct Worker;
    std::unique_ptr<Worker> worker_;
    Pool cap_frame_pool_;
    Session cap_session_;
    Item cap_item_;
    Token closed_token_, arrived_token_;
    const HWND hwnd_ = state.input == Input::no_window ? nullptr : reinterpret_cast<HWND>(1);
    winrt::com_ptr<Device> d3d_device_;
    winrt::com_ptr<Context> d3d_context_;
    winrt::com_ptr<Texture> readable_texture_;
    D3D11_TEXTURE2D_DESC texture_desc_ {};
    MaaWSError foreground_error_ {};
    const MaaWSError& last_error() const { return foreground_error_; }
    std::pair<int, int> last_capture_size_ {};
    uint64_t (*strict_native_now_ns_)() = nullptr;
    int64_t native_sample_time_ = 0;
    bool capturing_sample_ = false;
    bool idle_refresh_ = false;
    std::shared_ptr<std::atomic_bool> frame_ready_, source_closed_;
    bool source_closed_requires_reconnect_ = false;
    ~FramePoolScreencap();
    void inactive();
    bool validate_pending_frame(const CaptureFrame&) override;
    virtual std::optional<CaptureFrame> screencap();
    bool init();
    bool check_and_handle_size_changed();
    void uninit();
    void try_disable_border() {}
    void try_disable_cursor() {}
    void try_include_secondary_windows() {}
    std::optional<Image> capture_image() override;
    enum class ReadMode { Foreground, QueuedForeground, IdleRefresh };
    std::optional<Image> capture_on_worker(ReadMode mode);
    std::optional<Image> read_frame_on_worker(ReadMode mode);
    bool validate_native_time(uint64_t stamp, ReadMode mode);
    bool report_closed_item();
    bool init_texture(winrt::com_ptr<Texture>);
};
}
#define ID3D11Texture2D Texture
#define IInspectable Inspectable
#define IGraphicsCaptureItemInterop ItemInterop
#define D3D11CreateDevice create_device
#define CreateDirect3D11DeviceFromDXGIDevice create_interop_device
#define IsWindow valid_window
#define IsWindowVisible valid_window
#define IsIconic not_iconic
#define PseudoMinimizeHelper ProbeMinimizeHelper
#define duration_since poll_elapsed
#define CreateEventW create_wake_event
#define RoInitialize ro_initialize
#define RoUninitialize ro_uninitialize
#define SetThreadDpiAwarenessContext set_dpi
#define GetClientRect client
#define ClientToScreen screen
#define DwmGetWindowAttribute dwm_bounds
#define GetWindowRect fallback_bounds
#define GetLastError read_error
#define SetLastError write_error
#include "framepool_errors_extracted.inc"
#undef SetLastError
#undef GetLastError
#undef GetWindowRect
#undef DwmGetWindowAttribute
#undef ClientToScreen
#undef GetClientRect
#undef SetThreadDpiAwarenessContext
#undef RoUninitialize
#undef RoInitialize
#undef CreateEventW
#undef duration_since
#undef PseudoMinimizeHelper
#undef IsIconic
#undef IsWindowVisible
#undef IsWindow
#undef CreateDirect3D11DeviceFromDXGIDevice
#undef D3D11CreateDevice
#undef IGraphicsCaptureItemInterop
#undef IInspectable
#undef ID3D11Texture2D

static bool check(Input input, uint32_t expected, const char* step, int64_t native = 0, const char* domain = "",
                  int maps = 0, int unmaps = 0, int fallbacks = 0, const char* second_step = "") {
    state = {input};
    current_probe::FramePoolScreencap capture;
    auto frame = capture.capture_image();
    const auto& error = capture.last_error();
    const bool outcome = expected == MAA_WS_OK ?
        frame && !frame->empty() && frame->rows == 1 && frame->cols == 1 && std::memcmp(frame->data, state.pixel, 3) == 0 && !error.code :
        !frame && error.code == expected && error.stage == MAA_WS_STAGE_CAPTURE && error.method == MAA_WS_METHOD_FRAMEPOOL &&
        error.native_code == native && std::strcmp(error.native_domain, domain) == 0 &&
        std::strstr(error.message, step) && std::strstr(error.message, second_step);
    const bool ok = outcome && state.maps == maps && state.unmaps == unmaps && state.fallback == fallbacks;
    if (!ok) std::fprintf(stderr, "case %d/%s: code=%u native=%lld domain=%s message=%s map/unmap=%d/%d fallback=%d\n",
        static_cast<int>(input), step, error.code, static_cast<long long>(error.native_code), error.native_domain,
        error.message, state.maps, state.unmaps, state.fallback);
    return ok;
}

static bool error_matches(const MaaWSError& error, uint32_t code, const char* text, int64_t native = 0, const char* domain = "") {
    return error.code == code && error.stage == MAA_WS_STAGE_CAPTURE && error.method == MAA_WS_METHOD_FRAMEPOOL &&
        error.native_code == native && std::strcmp(error.native_domain, domain) == 0 && std::strstr(error.message, text);
}

static bool check_initialization(Input input, uint32_t code, const char* step, int64_t native, const char* domain,
                                 const char* cleanup, bool close_fails = false) {
    state = {input};
    state.close_fails = close_fails;
    current_probe::FramePoolScreencap capture;
    const auto failed = capture.capture_image();
    const auto error = capture.last_error();
    const bool before_thread = input == Input::wake_event;
    const bool startup_ok = before_thread || input == Input::ro_init ? state.ro_ended == 0 && state.dpi_set == 0 && state.creations == 0 :
        input == Input::dpi_init ? state.ro_ended == 1 && state.dpi_restored == 0 && state.creations == 0 :
        state.ro_ended == 0 && state.dpi_set == 1 && state.creations == 1;
    const int initial_worker_starts = before_thread ? 0 : 1;
    const bool failure_ok = !failed && state.ro_started == initial_worker_starts && startup_ok && state.acquired_frames == 0 &&
        error_matches(error, code, step, native, domain) && state.teardown == cleanup &&
        !state.closed && !state.arrived && state.released_devices == state.created_devices &&
        state.released_contexts == state.created_devices;
    state.input = Input::valid;
    state.close_fails = false;
    const auto recovered = capture.capture_image();
    const bool restart_worker = input == Input::ro_init || input == Input::dpi_init;
    const bool recovered_ok = recovered && !recovered->empty() && capture.last_error().code == MAA_WS_OK &&
        state.ro_started == (restart_worker ? 2 : 1) && state.acquired_frames == 1;
    capture.inactive();
    const bool stopped = state.teardown == std::string(cleanup) + "csap" && !state.closed && !state.arrived &&
        state.released_devices == state.created_devices && state.released_contexts == state.created_devices &&
        state.ro_ended == (input == Input::dpi_init ? 2 : 1) && state.dpi_restored == 1 && state.factory_clears == 1;
    if (!failure_ok || !recovered_ok || !stopped) std::fprintf(stderr,
        "initialization %s: failure=%d retry=%d stop=%d code=%u message=%s order=%s\n",
        step, failure_ok, recovered_ok, stopped, error.code, error.message, state.teardown.c_str());
    return failure_ok && recovered_ok && stopped;
}

static bool check_resize_failure() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    const auto initial = capture.capture_image();
    auto stale_closed = state.closed;
    state.width = 2;
    state.input = Input::arrived_handler;
    const auto failed = capture.capture_image();
    const bool failure_ok = initial && !initial->empty() && !failed && state.teardown == "csapcp" &&
        error_matches(capture.last_error(), MAA_WS_CAPTURE_FAILED, "FrameArrived", E_OUTOFMEMORY, "HRESULT");
    state.width = 1;
    state.input = Input::valid;
    const auto retried = capture.screencap();
    if (stale_closed) stale_closed(); // Late callback from the old item must not poison the new one.
    const bool ok = failure_ok && retried && !retried->image.empty() && capture.validate_pending_frame(*retried) && state.creations == 3;
    if (!ok) std::fprintf(stderr, "resize failure/retry: failure=%d retry=%d teardown=%s\n",
        failure_ok, bool(retried), state.teardown.c_str());
    return ok;
}

static bool check_closed_with_queued_frame(Input timing, int expected_maps) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    const auto initial = capture.capture_image();
    if (!initial || initial->empty() || !state.closed) return false;
    state.input = timing;
    const auto queued = capture.capture_image();
    const auto error = capture.last_error();
    const bool rejected = !queued && error_matches(error, MAA_WS_TARGET_CHANGED, "closed") &&
        state.maps == expected_maps && state.unmaps == expected_maps && state.acquired_frames == 2 &&
        state.teardown == "csap" && !state.closed && !state.arrived;
    state.input = Input::valid;
    const auto blocked = capture.capture_image();
    const bool needs_reconnect = !blocked && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed");
    capture.inactive();
    const auto retry = capture.capture_image();
    const bool ok = rejected && needs_reconnect && retry && !retry->empty() &&
        capture.last_error().code == MAA_WS_OK && state.creations == 2;
    if (!ok) std::fprintf(stderr, "Closed with queued frame %d: frame=%d code=%u maps/unmaps=%d/%d teardown=%s\n",
        static_cast<int>(timing), bool(queued), error.code, state.maps, state.unmaps, state.teardown.c_str());
    return ok;
}

static bool check_closed_on_cached_queue() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    // Stop idle refresh from consuming the notification before the foreground call.
    std::lock_guard lock(capture.capture_mutex_);
    capture.cache_timeout_ = true;
    const auto initial = capture.screencap();
    if (!initial || !state.arrived || !capture.cached_frame_) return false;
    const auto polls_before = state.polls;
    state.input = Input::target_closed;
    state.queued_frame = true;
    state.arrived();
    const auto frame = capture.screencap();
    const bool ok = !frame && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed") &&
        !capture.cached_frame_ && state.polls == polls_before + 1 && state.maps == 1 && state.teardown == "csap";
    if (!ok) std::fprintf(stderr, "Closed on cached queue: frame=%d code=%u cached=%d polls=%d teardown=%s\n",
        bool(frame), capture.last_error().code, capture.cached_frame_.has_value(), state.polls - polls_before, state.teardown.c_str());
    return ok;
}

static bool check_closed_during_publication(bool strict = false) {
    state = {Input::closed_during_publication};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    capture.cache_timeout_ = true;
    if (strict) {
        capture.operation_ = std::make_shared<mws::CaptureOperation>();
        capture.operation_->max_native_sample_age_ns = 100;
        capture.operation_->native_now_ns = []() -> uint64_t { return 100; };
        state.native_ticks = 1;
    }
    const auto frame = capture.screencap();
    const bool ok = !frame && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed") &&
        !capture.cached_frame_ && state.maps == 1 && state.unmaps == 1 && state.teardown == "csap";
    if (!ok) std::fprintf(stderr, "Closed at publication: frame=%d code=%u cached=%d teardown=%s\n",
        bool(frame), capture.last_error().code, capture.cached_frame_.has_value(), state.teardown.c_str());
    if (strict && capture.next_sample_) {
        std::fprintf(stderr, "closed before publication consumed sample=%llu\n", capture.next_sample_);
        return false;
    }
    return ok;
}

// A notification cannot be consumed by a host capture here: we do not call
// screencap while waiting, and sample the state only after the worker unlocks.
static bool wait_for_idle_poll(current_probe::FramePoolScreencap& capture, int before) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    do {
        {
            std::lock_guard lock(capture.capture_mutex_);
            if (state.polls > before || !capture.cached_frame_) return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

// The foreground operation is already bound when the worker wins the lock.
// One nanosecond cannot cover a readback: the old cache must survive.
static bool check_bound_library_age() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        capture.cache_timeout_ = true;
        if (!capture.screencap() || !state.arrived) return false;
        capture.operation_ = std::make_shared<mws::CaptureOperation>();
        capture.operation_->max_sample_age_ns = 1;
        before = state.polls;
        state.pixel[0] = 42;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) return false;
    std::lock_guard lock(capture.capture_mutex_);
    if (!capture.cached_frame_ || state.maps != 2) return false;
    const auto& cached = *capture.cached_frame_;
    std::fprintf(stderr, "library-only cache sample=%llu marker=%u\n", cached.sample.sample_id, cached.image.data[0]);
    return cached.sample.sample_id == 1 && cached.image.data[0] == 9;
}

static bool check_extension_thread(bool strict) {
    struct Extension final : current_probe::FramePoolScreencap {
        const DWORD caller = GetCurrentThreadId();
        std::atomic<int> host{0}, worker{0};
        std::optional<CaptureFrame> screencap() override {
            ++(GetCurrentThreadId() == caller ? host : worker);
            return FramePoolScreencap::screencap();
        }
    };
    state = {Input::valid};
    Extension capture;
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        capture.cache_timeout_ = true;
        if (strict) {
            capture.operation_ = std::make_shared<mws::CaptureOperation>();
            capture.operation_->max_native_sample_age_ns = 1'000;
            capture.operation_->native_now_ns = []() -> uint64_t { return 11'000; };
        }
        state.native_ticks = 100;
        if (!capture.screencap() || !state.arrived) return false;
        before = state.polls;
        state.native_ticks = 110;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) return false;
    std::lock_guard lock(capture.capture_mutex_);
    std::fprintf(stderr, "extension strict=%d host=%d worker=%d\n", strict, capture.host.load(), capture.worker.load());
    return capture.host == 1 && capture.worker == 0 && capture.cached_frame_ &&
           capture.cached_frame_->sample.sample_id == 2 && capture.cached_frame_->sample.native_sampled_at_ns == 11'000;
}

static bool check_idle_refresh_replay() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    capture.cache_timeout_ = true;
    const auto first = capture.screencap();
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        if (!first || !state.arrived || first->sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC ||
            first->sample.native_sampled_at_ns != uint64_t(state.acquired_frames) * 100) return false;
        before = state.polls;
        state.pixel[0] = 42;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) {
        std::fputs("Idle refresh: worker never consumed FrameArrived\n", stderr);
        return false;
    }
    {
        std::lock_guard lock(capture.capture_mutex_);
        if (state.polls != before + 1 || state.maps != 2 || state.unmaps != 2 ||
            !capture.cached_frame_ || capture.cached_frame_->sample.sample_id != first->sample.sample_id + 1) return false;
        // A wake without a new frame must not replace the refreshed sample.
        before = state.polls;
        state.input = Input::no_update;
        state.pixel[0] = 99;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) {
        std::fputs("Idle refresh: worker never consumed empty notification\n", stderr);
        return false;
    }
    std::lock_guard lock(capture.capture_mutex_);
    const auto replay = capture.screencap();
    if (first->sample.protected_content_status != MAA_WS_PROTECTED_CONTENT_UNKNOWN ||
        (replay && replay->sample.protected_content_status != MAA_WS_PROTECTED_CONTENT_UNKNOWN)) return false;
    const bool reused = replay && !replay->image.empty() && replay->image.data[0] == 42 &&
        replay->sample.flags == MAA_WS_SAMPLE_REUSED && replay->sample.sample_id == first->sample.sample_id + 1 &&
        replay->sample.session_id == first->sample.session_id && replay->sample.sampled_at_ns >= first->sample.sampled_at_ns &&
        replay->sample.native_clock == MAA_WS_NATIVE_CLOCK_WINDOWS_QPC &&
        replay->sample.native_sampled_at_ns == first->sample.native_sampled_at_ns + 100;
    if (reused) replay->image.data[0] = 111; // The client's copy must not mutate the cache.
    const auto again = capture.screencap();
    const bool ok = reused && again && again->image.data[0] == 42 && again->sample.sample_id == replay->sample.sample_id &&
        again->sample.sampled_at_ns == replay->sample.sampled_at_ns &&
        again->sample.native_sampled_at_ns == replay->sample.native_sampled_at_ns && again->sample.native_clock == replay->sample.native_clock &&
        first->image.data[0] == 9 &&
        state.maps == 2 && state.unmaps == 2 && state.creations == 1 && capture.last_error().code == MAA_WS_OK;
    if (!ok) std::fputs("Idle refresh: replay did not preserve latest pixels, sample identity, or buffer ownership\n", stderr);
    return ok;
}

static uint64_t read_native_now_ns() { return state.native_now_ns; }

static std::optional<CaptureFrame> seed_strict_cache(current_probe::FramePoolScreencap& capture) {
    capture.cache_timeout_ = true;
    capture.operation_ = std::make_shared<mws::CaptureOperation>();
    capture.operation_->max_native_sample_age_ns = 1'000;
    capture.operation_->native_now_ns = read_native_now_ns;
    state.native_now_ns = 10'001;
    state.native_ticks = 100;
    return capture.screencap();
}

static bool check_strict_native_read_error(Input input, uint32_t expected_code, uint32_t operation_stage,
                                           uint32_t expected_stage, const char* step, HRESULT native) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    const auto first = seed_strict_cache(capture);
    if (!first || !state.arrived || !capture.cached_frame_ || first->sample.native_sampled_at_ns != 10'000) return false;

    // Force the queued read to run in this operation. The 1 ns old cached
    // sample would otherwise be eligible for replay if treated as a timeout.
    const auto polls_before = state.polls;
    capture.operation_->stage = operation_stage;
    state.input = input;
    state.queued_frame = true;
    state.arrived();
    const auto rejected = capture.screencap();
    const auto& error = capture.last_error();
    const bool ok = !rejected && error.code == expected_code && error.stage == expected_stage &&
        error.method == MAA_WS_METHOD_FRAMEPOOL && error.native_code == native &&
        std::strcmp(error.native_domain, "HRESULT") == 0 && std::strstr(error.message, step) &&
        state.polls == polls_before + 1 && state.maps == 1 && state.unmaps == 1;
    if (!ok) std::fprintf(stderr,
        "Strict FramePool %s: frame=%d code=%u stage=%u method=%llu native=%lld domain=%s message=%s polls=%d map/unmap=%d/%d\n",
        step, bool(rejected), error.code, error.stage, static_cast<unsigned long long>(error.method),
        static_cast<long long>(error.native_code), error.native_domain, error.message,
        state.polls - polls_before, state.maps, state.unmaps);
    return ok;
}

static bool check_missing_native_time() {
    return check_strict_native_read_error(Input::timestamp_throws, MAA_WS_STALE_FRAME,
        MAA_WS_STAGE_CONNECT, MAA_WS_STAGE_CONNECT, "SystemRelativeTime", E_UNEXPECTED);
}

static bool check_invalid_native_timestamp_with_cache(int64_t invalid_ticks) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    const auto first = seed_strict_cache(capture);
    if (!first || !state.arrived || first->sample.native_sampled_at_ns != 10'000) return false;

    // The valid cached frame is just 1 ns old. Invalid evidence in the
    // explicitly queued foreground read must not turn into a cacheable timeout.
    state.native_ticks = invalid_ticks;
    state.queued_frame = true;
    state.arrived();
    const auto invalid = capture.screencap();
    const auto& error = capture.last_error();
    const bool rejected = !invalid && error.code == MAA_WS_STALE_FRAME &&
        error.stage == MAA_WS_STAGE_CAPTURE && error.method == MAA_WS_METHOD_FRAMEPOOL;
    if (!rejected) std::fprintf(stderr, "FramePool invalid native ticks %lld: frame=%d code=%u message=%s\n",
        static_cast<long long>(invalid_ticks), bool(invalid), error.code, error.message);
    return rejected;
}

static bool wait_log_observed = false;
static void fail_wait_log(mws::LogLevel, const std::string& message) {
    if (message.find("event=native_wait") != std::string::npos) {
        wait_log_observed = true;
        throw std::runtime_error("host log sink failure");
    }
}

static bool check_native_wait(uint64_t lead) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    capture.operation_ = std::make_shared<mws::CaptureOperation>();
    capture.operation_->max_native_sample_age_ns = 1;
    capture.operation_->native_now_ns = read_native_now_ns;
    state.native_ticks = 100'000;
    state.native_now_ns = 10'000'000 - lead;
    state.on_wait = [lead] { if (state.wait_elapsed >= lead) state.native_now_ns = 10'000'000; };
    capture.diagnostics_ = true;
    wait_log_observed = false;
    auto sink = std::exchange(mws::g_log_sink, fail_wait_log);
    auto frame = capture.screencap();
    mws::g_log_sink = sink;
    if (!wait_log_observed) return false;
    const bool ok = frame && frame->sample.native_sampled_at_ns == 10'000'000 &&
                    frame->sample.sample_id == 1 && state.maps == 1 && state.waits == (lead == 1 ? 1 : 5);
    if (!ok) std::fprintf(stderr, "lead=%llu waits=%d maps=%d error=%s\n", lead, state.waits, state.maps, capture.last_error().message);
    return ok;
}

// The worker is descheduled after reading QPC, before it can arm the timer.
static bool check_preempted_arrival(uint64_t age, uint32_t expected) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    auto op = capture.operation_ = std::make_shared<mws::CaptureOperation>();
    op->max_native_sample_age_ns = 3'000'000;
    state.native_ticks = 120'000;
    state.native_now_ns = 12'000'000 + age;
    state.delay_budget_read = true;
    op->native_now_ns = []() -> uint64_t { return state.wait_elapsed ? state.native_now_ns : 10'000'000; };
    auto frame = capture.screencap();
    const auto& error = capture.last_error();
    std::fprintf(stderr, "preempted age=%llu code=%u waits=%d maps=%d %s\n", age, error.code, state.waits, state.maps, error.message);
    if (state.waits || error.code != expected) return false;
    if (expected == MAA_WS_OK) return frame && state.maps == 1 && frame->sample.native_sampled_at_ns == 12'000'000;
    return !frame && !state.maps && std::strcmp(error.message, "Native sample is too old") == 0;
}

static bool check_partial_preemption(uint64_t pause_ns, int expected_waits) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    auto op = capture.operation_ = std::make_shared<mws::CaptureOperation>();
    state.native_ticks = 120'000;
    state.setup_delay_ns = pause_ns;
    op->max_native_sample_age_ns = 1'500'000;
    op->native_now_ns = []() -> uint64_t { return 10'000'000 + state.wait_elapsed; };
    auto frame = capture.screencap();
    std::fprintf(stderr, "setup=%llu elapsed=%llu waits=%d code=%u\n", pause_ns, state.wait_elapsed, state.waits, capture.last_error().code);
    return frame && frame->sample.native_sampled_at_ns == 12'000'000 && state.waits == expected_waits &&
           state.wait_elapsed == std::max<uint64_t>(pause_ns, 2'000'000) && state.maps == 1;
}

static bool check_preempted_interruption(uint32_t expected) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    auto op = capture.operation_ = std::make_shared<mws::CaptureOperation>();
    mws::CaptureCancellationTestAccess::arm(*op);
    op->max_native_sample_age_ns = 3'000'000;
    state.native_ticks = 120'000;
    state.delay_budget_read = true;
    state.on_wait = [&] {
        if (expected == MAA_WS_CANCELLED) op->cancellation->request();
        else if (expected == MAA_WS_DEADLINE_EXCEEDED) op->deadline_ns = 0;
        else state.closed();
    };
    op->native_now_ns = []() -> uint64_t {
        if (!state.wait_elapsed) return 10'000'000;
        state.on_wait(); // Interrupt during the final read, not during a timer pause.
        return 15'000'000;
    };
    return !capture.screencap() && capture.last_error().code == expected && !state.waits && !state.maps;
}

struct WaitScenario {
    const char* name;
    uint32_t error;
    int waits;
    void (*on_wait)(mws::CaptureOperation&);
    const char* message = nullptr;
    int64_t ticks = 110'000;
    uint64_t now = 10'000'000;
    bool queued = false;
    uint64_t limit = 100;
    bool preempted = false;
};
static const WaitScenario scenarios[] = {
    {"distant", MAA_WS_STALE_FRAME, 0, nullptr, "FramePool native lead exceeds wait budget", 160'000, 10'999'999},
    {"stopped", MAA_WS_STALE_FRAME, 5, nullptr, "FramePool native wait expired"},
    {"preempted", MAA_WS_STALE_FRAME, 0, nullptr, "FramePool native wait expired", 110'000, 10'000'000, false, 100, true},
    {"backwards", MAA_WS_STALE_FRAME, 1, [](auto&) { --state.native_now_ns; }, "FramePool native clock moved backwards"},
    {"missing", MAA_WS_STALE_FRAME, 1, [](auto&) { state.native_now_ns = 0; }, "Native clock is unavailable"},
    {"late", MAA_WS_STALE_FRAME, 1, [](auto&) { state.native_now_ns = 11'000'101; }, "Native sample is too old"},
    {"cancel", MAA_WS_CANCELLED, 1, [](auto& op) { op.cancellation->request(); }},
    {"deadline", MAA_WS_DEADLINE_EXCEEDED, 1, [](auto& op) { op.deadline_ns = 0; }},
    {"closed", MAA_WS_TARGET_CHANGED, 1, [](auto&) { state.closed(); }},
    {"queued", MAA_WS_OK, 1, [](auto&) { state.native_now_ns = 11'000'000; }, nullptr, 110'000, 10'000'000, true},
    {"disabled", MAA_WS_OK, 0, nullptr, nullptr, 110'000, 10'000'000, false, 0},
};
static bool check_wait_outcome(const WaitScenario& test) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    auto op = capture.operation_ = std::make_shared<mws::CaptureOperation>();
    op->max_native_sample_age_ns = test.limit;
    op->native_now_ns = read_native_now_ns;
    mws::CaptureCancellationTestAccess::arm(*op);
    capture.cache_timeout_ = true;
    state.native_now_ns = 10'000'000;
    state.native_ticks = 100'000;
    auto seed = capture.screencap();
    if (!seed || !state.arrived) return false;
    state.delay_budget_read = test.preempted;
    state.native_ticks = test.ticks;
    state.native_now_ns = test.now;
    if (test.queued) { state.queued_frame = true; state.arrived(); }
    if (test.on_wait) state.on_wait = [&] { test.on_wait(*op); };
    const auto polls = state.polls;
    auto result = capture.screencap();
    if (state.waits != test.waits) { std::fprintf(stderr, "%s waits=%d expected=%d\n", test.name, state.waits, test.waits); return false; }
    if (test.error == MAA_WS_OK)
        return result && result->sample.native_sampled_at_ns == 11'000'000 && result->sample.sample_id == 2 &&
               (!test.queued || state.polls == polls + 1);
    if (result || capture.last_error().code != test.error || state.maps != 1) return false;
    if (test.message && std::strcmp(capture.last_error().message, test.message)) return false;
    if (test.error != MAA_WS_STALE_FRAME) return true;
    if (!capture.cached_frame_ || capture.cached_frame_->sample.sample_id != 1) return false;
    state.native_ticks = 105'000;
    state.native_now_ns = 10'500'000;
    auto recovered = capture.screencap();
    return recovered && recovered->sample.sample_id == 2 && recovered->sample.native_sampled_at_ns == 10'500'000;
}

static bool check_future_native_recovery(bool background) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    capture.operation_ = std::make_shared<mws::CaptureOperation>();
    capture.operation_->max_native_sample_age_ns = 100;
    capture.operation_->native_now_ns = read_native_now_ns;
    state.native_now_ns = 10'000;
    capture.cache_timeout_ = background;
    if (background) {
        state.native_ticks = 99;
        if (!capture.screencap()) return false;
    }
    state.native_ticks = 200; // A future sample must not advance the duplicate watermark.
    if (background) {
        auto operation = std::exchange(capture.operation_, nullptr);
        state.queued_frame = true;
        current_probe::IdleRefreshScope refresh(capture.idle_refresh_);
        const auto invalid = capture.screencap();
        capture.operation_ = operation;
        if (invalid || state.waits) {
            std::fprintf(stderr, "FramePool background future frame=%d waits=%d\n", bool(invalid), state.waits);
            return false;
        }
    } else if (capture.screencap() || capture.last_error().code != MAA_WS_STALE_FRAME) return false;
    state.native_ticks = 100;
    state.queued_frame = true;
    state.arrived();
    auto valid = capture.screencap();
    if (!valid) std::fprintf(stderr, "FramePool recovery after future: code=%u %s\n",
                             capture.last_error().code, capture.last_error().message);
    return valid && valid->sample.native_sampled_at_ns == 10'000;
}

static bool check_duplicate_after_expiry() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    auto op = capture.operation_ = std::make_shared<mws::CaptureOperation>();
    op->max_native_sample_age_ns = 100;
    op->native_now_ns = read_native_now_ns;
    state.native_ticks = 100;
    state.native_now_ns = 10'000;
    if (!capture.screencap()) return false;
    state.native_now_ns = 10'101;
    if (capture.screencap()) return false;
    std::fprintf(stderr, "expired duplicate code=%u maps=%d\n", capture.last_error().code, state.maps);
    return capture.last_error().code == MAA_WS_TIMEOUT && state.maps == 1 && state.waits == 0;
}

static bool check_idle_operation_isolation(bool close) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    auto op = std::make_shared<mws::CaptureOperation>();
    op->max_native_sample_age_ns = 100;
    op->native_now_ns = read_native_now_ns;
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        if (!seed_strict_cache(capture)) return false;
        capture.operation_ = op;
        op->deadline_ns = 0;
        state.native_ticks = 110;
        state.native_now_ns = 11'000;
        if (close) state.input = Input::closed_during_publication;
        before = state.polls;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) return false;
    std::lock_guard lock(capture.capture_mutex_);
    if (capture.operation_ != op || capture.last_error().code != MAA_WS_OK || state.waits) return false;
    if (close) return !capture.cached_frame_ && capture.next_sample_ == 1 && state.teardown == "csap";
    return capture.cached_frame_ && capture.cached_frame_->sample.sample_id == 2 &&
           !capture.screencap() && capture.last_error().code == MAA_WS_DEADLINE_EXCEEDED;
}

static bool check_bound_idle_identity() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        if (!seed_strict_cache(capture)) return false;
        // The Manager has bound the next operation but not started capture.
        capture.operation_ = std::make_shared<mws::CaptureOperation>(*capture.operation_);
        state.native_ticks = 110;
        state.native_now_ns = 11'000;
        before = state.polls;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) return false;
    std::lock_guard lock(capture.capture_mutex_);
    state.input = Input::no_update;
    auto replay = capture.screencap();
    if (!replay || replay->sample.flags != MAA_WS_SAMPLE_REUSED || replay->sample.native_sampled_at_ns != 11'000) return false;
    state.input = Input::valid;
    state.saw_no_frame = false;
    state.native_ticks = 120;
    state.native_now_ns = 12'000;
    state.queued_frame = true;
    state.arrived();
    auto next = capture.screencap();
    if (!next || next->sample.native_sampled_at_ns != 12'000) return false;
    std::fprintf(stderr, "bound idle replay=%llu new=%llu\n", replay->sample.sample_id, next->sample.sample_id);
    return replay->sample.sample_id == 2 && next->sample.sample_id == 3 && next->sample.flags == MAA_WS_SAMPLE_NEW;
}

static bool check_native_age_and_refresh(bool late) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    constexpr uint64_t limit_ns = 1'000, first_ns = 10'000, refreshed_ns = 12'000;
    const auto operation = std::make_shared<mws::CaptureOperation>();
    operation->max_native_sample_age_ns = limit_ns;
    operation->native_now_ns = read_native_now_ns;
    std::optional<CaptureFrame> first;
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        capture.cache_timeout_ = true;
        state.native_ticks = 100;
        state.native_now_ns = first_ns + limit_ns;
        capture.operation_ = operation;
        first = capture.screencap();
        if (!first || first->sample.native_sampled_at_ns != first_ns ||
            first->sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC ||
            first->sample.flags != MAA_WS_SAMPLE_NEW || !state.arrived) return false;

        // A second frame with the same timestamp is not a new image. Keep the
        // queued delivery under the foreground lock so idle refresh can't race it.
        before = state.polls;
        state.pixel[0] = 55;
        state.queued_frame = true;
        state.arrived();
        const auto duplicate = capture.screencap();
        if (!duplicate || duplicate->sample.flags != MAA_WS_SAMPLE_REUSED ||
            duplicate->sample.sample_id != first->sample.sample_id || duplicate->sample.native_sampled_at_ns != first_ns ||
            duplicate->image.data[0] != 9 || state.maps != 1 || state.polls <= before) return false;

        ++state.native_now_ns;
        state.input = Input::no_update;
        if (capture.screencap() || capture.last_error().code != MAA_WS_STALE_FRAME ||
            capture.last_error().stage != MAA_WS_STAGE_CAPTURE || capture.last_error().method != MAA_WS_METHOD_FRAMEPOOL)
            return false;

        // Idle refresh has no caller operation. A later operation must still
        // check the exact native timestamp stored with those refreshed pixels.
        capture.operation_.reset();
        before = state.polls;
        state.input = Input::valid;
        state.native_ticks = 120;
        state.native_now_ns = refreshed_ns; // The worker observes this present before foreground reuse.
        state.pixel[0] = 42;
        state.queued_frame = true;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) return false;
    std::lock_guard lock(capture.capture_mutex_);
    capture.operation_ = operation;
    state.input = Input::no_update;
    state.native_now_ns = refreshed_ns + limit_ns;
    const auto replay = capture.screencap();
    if (!replay || replay->sample.flags != MAA_WS_SAMPLE_REUSED || replay->sample.sample_id <= first->sample.sample_id ||
        replay->sample.session_id != first->sample.session_id || replay->sample.native_sampled_at_ns != refreshed_ns ||
        replay->sample.native_clock != MAA_WS_NATIVE_CLOCK_WINDOWS_QPC ||
        replay->sample.protected_content_status != MAA_WS_PROTECTED_CONTENT_UNKNOWN ||
        replay->image.data[0] != 42 || first->image.data[0] != 9 || state.maps != 2 || state.unmaps != 2) return false;

    ++state.native_now_ns;
    if (capture.screencap() || capture.last_error().code != MAA_WS_STALE_FRAME) return false;

    // A newer frame can still be too old in QPC time; a subsequent fresh one
    // must recover without taking on the rejected sample's metadata or pixels.
    state.input = Input::valid;
    state.native_ticks = 130;
    state.native_now_ns = late ? 14'000 : 14'001;
    if (late) operation->native_now_ns = [] { return state.native_now_ns + (state.maps == 3 ? 1 : 0); };
    state.queued_frame = true;
    state.arrived();
    if (capture.screencap() || capture.last_error().code != MAA_WS_STALE_FRAME) return false;
    const auto watermark = capture.native_sample_time_;
    const int maps = state.maps;
    const bool preserved = capture.cached_frame_ && capture.cached_frame_->sample.sample_id == replay->sample.sample_id;
    state.native_ticks = 140;
    state.native_now_ns = 14'001;
    state.pixel[0] = 81;
    state.queued_frame = true;
    state.arrived();
    const auto recovered = capture.screencap();
    if (recovered) std::fprintf(stderr, "rejected late=%d maps=%d watermark=%lld ids=%llu->%llu\n", late, maps,
                                 watermark, replay->sample.sample_id, recovered->sample.sample_id);
    return maps == (late ? 3 : 2) && watermark == 120 && preserved && recovered &&
        recovered->sample.flags == MAA_WS_SAMPLE_NEW && recovered->sample.sample_id == replay->sample.sample_id + 1 &&
        recovered->sample.native_sampled_at_ns == 14'000 && recovered->image.data[0] == 81 && capture.last_error().code == MAA_WS_OK;
}

static bool check_idle_refresh_failure(Input input, uint32_t code, const char* step, HRESULT native, bool tears_down) {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    capture.cache_timeout_ = true;
    const auto first = capture.screencap();
    int before;
    {
        std::lock_guard lock(capture.capture_mutex_);
        if (!first || !state.arrived) return false;
        before = state.polls;
        state.input = input;
        state.queued_frame = input != Input::device_removed;
        state.arrived();
    }
    if (!wait_for_idle_poll(capture, before)) {
        std::fprintf(stderr, "Idle %s: worker never consumed FrameArrived\n", step);
        return false;
    }
    std::lock_guard lock(capture.capture_mutex_);
    const auto background = capture.error_;
    const bool invalidated = !capture.cached_frame_ &&
        error_matches(background, code, step, native, native ? "HRESULT" : "") &&
        capture.last_error().code == MAA_WS_OK && state.polls == before + 1 &&
        state.maps == (input == Input::map_denied ? 2 : 1) && state.unmaps == 1 &&
        state.teardown == (tears_down ? "csap" : "");
    state.input = Input::no_update;
    if (input == Input::target_closed) {
        // Closed remains latched until inactive(); reconnect is refused rather than silently retrying.
        const auto blocked = capture.screencap();
        const bool rejected = !blocked && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed");
        capture.inactive();
        const auto next = capture.screencap();
        const bool ok = invalidated && rejected && !next && !capture.cached_frame_ &&
            error_matches(capture.last_error(), MAA_WS_TIMEOUT, "timed out");
        if (!ok) std::fprintf(stderr, "Idle %s: rejected=%d background=%u foreground=%u replay=%d teardown=%s\n",
            step, rejected, background.code, capture.last_error().code, bool(next), state.teardown.c_str());
        return ok;
    }
    const auto next = capture.screencap();
    const bool ok = invalidated && !next && !capture.cached_frame_ &&
        error_matches(capture.last_error(), MAA_WS_TIMEOUT, "timed out");
    if (!ok) std::fprintf(stderr, "Idle %s: background=%u foreground=%u replay=%d teardown=%s\n",
        step, background.code, capture.last_error().code, bool(next), state.teardown.c_str());
    return ok;
}

static bool check_replay_policy() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    capture.cache_timeout_ = true;
    if (!capture.screencap()) return false;
    state.input = Input::no_update;
    capture.operation_ = std::make_shared<mws::CaptureOperation>();
    capture.operation_->policy_flags = MAA_WS_POLICY_FRESH_ONLY;
    const bool fresh_only = !capture.screencap() &&
        error_matches(capture.last_error(), MAA_WS_STALE_FRAME, "freshness") && capture.cached_frame_;
    capture.operation_.reset();
    state.layout_during_replay = true;
    const bool layout_changed = !capture.screencap() &&
        error_matches(capture.last_error(), MAA_WS_LAYOUT_CHANGED, "crop changed") && !capture.cached_frame_;
    state.layout_during_replay = false;
    const bool still_empty = !capture.screencap() && error_matches(capture.last_error(), MAA_WS_TIMEOUT, "timed out");
    const bool ok = fresh_only && layout_changed && still_empty && state.maps == 1;
    if (!ok) std::fprintf(stderr, "Replay guards: fresh_only=%d layout=%d no_old_frame=%d\n", fresh_only, layout_changed, still_empty);
    return ok;
}

static bool check_close_while_validating_replay() {
    state = {Input::valid};
    current_probe::FramePoolScreencap capture;
    std::lock_guard lock(capture.capture_mutex_);
    capture.cache_timeout_ = true;
    if (!capture.screencap()) return false;
    state.input = Input::no_update;
    state.close_on_bounds_check = state.bounds_checks + 2; // Close during the last replay validation.
    const auto retained = capture.screencap();
    const auto error = capture.last_error();
    const bool rejected = !retained && error_matches(error, MAA_WS_TARGET_CHANGED, "closed") && !capture.cached_frame_;
    const auto next = capture.screencap();
    const bool ok = rejected && !next && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed") &&
        state.maps == 1 && state.unmaps == 1 && state.teardown == "csap";
    if (!ok) std::fprintf(stderr, "Closed while validating replay: frame=%d code=%u next=%d teardown=%s\n",
        bool(retained), error.code, bool(next), state.teardown.c_str());
    return ok;
}

static bool check_worker_quit_message_is_not_a_stop_request() {
    std::atomic<DWORD> worker_id{0};
    state = {Input::valid};
    state.worker_id = &worker_id;
    current_probe::FramePoolScreencap capture;
    const auto first = capture.capture_image();
    if (!first || !worker_id.load()) return false;
    // Shutdown is controlled by the stop token and wake handle, not a native
    // thread message. A posted WM_QUIT must not strand the next capture task.
    if (!PostThreadMessageW(worker_id.load(), WM_QUIT, 0, 0)) return false;
    const auto next = capture.capture_image();
    capture.inactive();
    const bool ok = next && state.teardown == "csap" && state.ro_started == 1 && state.ro_ended == 1;
    if (!ok) std::fputs("Worker did not service the next task and shut down after WM_QUIT\n", stderr);
    return ok;
}

static bool check_closed_without_frame() {
    state = {Input::closed_no_frame};
    current_probe::FramePoolScreencap capture;
    const auto frame = capture.capture_image();
    const bool ok = !frame && error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed") &&
        state.maps == 0 && state.acquired_frames == 0 && state.polls == 1 &&
        state.teardown == "csap" && !state.closed && !state.arrived;
    if (!ok) std::fprintf(stderr, "Closed with no frame: frame=%d code=%u order=%s\n",
        bool(frame), capture.last_error().code, state.teardown.c_str());
    return ok;
}

static bool check_pending_and_shutdown() {
    state = {Input::valid};
    bool pending_rejected;
    {
        current_probe::FramePoolScreencap capture;
        const auto first = capture.screencap();
        if (!first || first->image.empty() || !state.closed) return false;
        state.closed();
        pending_rejected = !capture.validate_pending_frame(*first) &&
            error_matches(capture.last_error(), MAA_WS_TARGET_CHANGED, "closed before publication");
        state.close_fails = true;
    }
    const bool ok = pending_rejected && state.teardown == "csap" && !state.arrived && !state.closed &&
        state.released_devices == 1 && state.released_contexts == 1 && state.ro_started == 1 &&
        state.ro_ended == 1 && state.dpi_restored == 1 && state.factory_clears == 1;
    if (!ok) std::fprintf(stderr, "pending rejection/destructor: rejected=%d teardown=%s\n", pending_rejected, state.teardown.c_str());
    return ok;
}

static bool check_drain_budget(int queued) {
    state = {Input::valid};
    state.drain_fixture = queued;
    current_probe::FramePoolScreencap capture;
    const auto image = capture.capture_image();
    const auto error = capture.last_error();
    const bool drained = queued <= 16;
    const bool ok = drained ? image && !image->empty() && !error.code && state.discarded_frames == queued &&
        state.polls == queued + 2 && state.maps == 1 && state.unmaps == 1 && state.teardown.empty() :
        !image && error_matches(error, MAA_WS_CAPTURE_FAILED, "frame budget") && state.discarded_frames == 17 &&
        state.polls == 17 && !state.maps && !state.unmaps && state.teardown == "csap";
    std::printf("drain queued=%d image=%d code=%u polls=%d discarded=%d maps=%d unmaps=%d cleanup=%s\n",
        queued, bool(image), error.code, state.polls, state.discarded_frames, state.maps, state.unmaps, state.teardown.c_str());
    return ok;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "missing-native-time") == 0) return check_missing_native_time() ? 0 : 1;
    if (argc == 2 && std::strcmp(argv[1], "drain-budget") == 0) {
        const bool below = check_drain_budget(15);
        const bool exact = check_drain_budget(16);
        const bool above = check_drain_budget(17);
        return below && exact && above ? 0 : 1;
    }
    bool ok = true;
    ok &= check_drain_budget(15);
    ok &= check_drain_budget(16);
    ok &= check_drain_budget(17);
    ok &= check(Input::no_window, MAA_WS_TARGET_NOT_FOUND, "window handle");
    ok &= check(Input::no_surface, MAA_WS_CAPTURE_FAILED, "no surface");
    ok &= check(Input::surface_throws, MAA_WS_PERMISSION_DENIED, "Surface", E_ACCESSDENIED, "HRESULT");
    ok &= check(Input::surface_qi, MAA_WS_CAPTURE_FAILED, "IDirect3DDxgiInterfaceAccess", E_NOINTERFACE, "HRESULT");
    ok &= check(Input::texture_qi, MAA_WS_CAPTURE_FAILED, "GetInterface", E_NOINTERFACE, "HRESULT");
    ok &= check(Input::null_texture, MAA_WS_CAPTURE_FAILED, "no texture");
    ok &= check(Input::timestamp_throws, MAA_WS_CAPTURE_FAILED, "SystemRelativeTime", E_UNEXPECTED, "HRESULT");
    ok &= check(Input::content_size_throws, MAA_WS_CAPTURE_FAILED, "ContentSize", E_FAIL, "HRESULT");
    ok &= check(Input::staging, MAA_WS_CAPTURE_FAILED, "CreateTexture2D", E_OUTOFMEMORY, "HRESULT");
    ok &= check(Input::map_denied, MAA_WS_PERMISSION_DENIED, "Map", E_ACCESSDENIED, "HRESULT", 1);
    ok &= check(Input::bad_mapping, MAA_WS_CAPTURE_FAILED, "invalid BGRA storage", 0, "", 1, 1);
    ok &= check(Input::client, MAA_WS_CAPTURE_FAILED, "GetClientRect", ERROR_INVALID_WINDOW_HANDLE, "Win32", 1, 1);
    ok &= check(Input::origin_without_error, MAA_WS_CAPTURE_FAILED, "ClientToScreen", 0, "", 1, 1);
    ok &= check(Input::both_bounds, MAA_WS_CAPTURE_FAILED, "GetWindowRect", ERROR_ACCESS_DENIED, "Win32", 1, 1, 1, "DwmGetWindowAttribute: 0x80004005");
    ok &= check(Input::dwm_only, MAA_WS_CAPTURE_FAILED, "GetWindowRect", E_FAIL, "HRESULT", 1, 1, 1, "DwmGetWindowAttribute: 0x80004005");
    ok &= check(Input::empty_client, MAA_WS_UNSUPPORTED_GEOMETRY, "client area", 0, "", 1, 1);
    ok &= check(Input::invalid_bounds, MAA_WS_UNSUPPORTED_GEOMETRY, "invalid frame bounds", 0, "", 1, 1);
    ok &= check(Input::extreme_origin, MAA_WS_UNSUPPORTED_GEOMETRY, "do not fit", 0, "", 1, 1);
    ok &= check(Input::fallback, MAA_WS_OK, "valid fallback", 0, "", 1, 1, 1);
    ok &= check(Input::valid, MAA_WS_OK, "valid DWM bounds", 0, "", 1, 1);
    ok &= check_initialization(Input::wake_event, MAA_WS_CAPTURE_FAILED, "CreateEventW", ERROR_NOT_ENOUGH_MEMORY, "Win32", "");
    ok &= check_initialization(Input::ro_init, MAA_WS_CAPTURE_FAILED, "RoInitialize", RPC_E_CHANGED_MODE, "HRESULT", "");
    ok &= check_initialization(Input::dpi_init, MAA_WS_CAPTURE_FAILED, "SetThreadDpiAwarenessContext", ERROR_ACCESS_DENIED, "Win32", "");
    ok &= check_initialization(Input::device_create, MAA_WS_CAPTURE_FAILED, "D3D11CreateDevice", E_OUTOFMEMORY, "HRESULT", "");
    ok &= check_initialization(Input::activation, MAA_WS_CAPTURE_FAILED, "activation", REGDB_E_CLASSNOTREG, "HRESULT", "");
    ok &= check_initialization(Input::item_interop, MAA_WS_CAPTURE_FAILED, "IGraphicsCaptureItemInterop", E_NOINTERFACE, "HRESULT", "");
    ok &= check_initialization(Input::create_item, MAA_WS_PERMISSION_DENIED, "CreateForWindow", E_ACCESSDENIED, "HRESULT", "");
    ok &= check_initialization(Input::closed_handler, MAA_WS_CAPTURE_FAILED, "Closed registration", E_FAIL, "HRESULT", "");
    ok &= check_initialization(Input::item_size, MAA_WS_UNSUPPORTED_GEOMETRY, "invalid size", 0, "", "c");
    ok &= check_initialization(Input::create_pool, MAA_WS_CAPTURE_FAILED, "CreateFreeThreaded", E_FAIL, "HRESULT", "c");
    ok &= check_initialization(Input::arrived_handler, MAA_WS_CAPTURE_FAILED, "FrameArrived registration", E_OUTOFMEMORY, "HRESULT", "cp");
    ok &= check_initialization(Input::create_session, MAA_WS_PERMISSION_DENIED, "CreateCaptureSession", E_ACCESSDENIED, "HRESULT", "cap");
    ok &= check_initialization(Input::start_capture, MAA_WS_PERMISSION_DENIED, "StartCapture", E_ACCESSDENIED, "HRESULT", "csap", true);
    ok &= check_resize_failure();
    ok &= check_pending_and_shutdown();
    ok &= check_worker_quit_message_is_not_a_stop_request();
    ok &= check_closed_without_frame();
    ok &= check_closed_with_queued_frame(Input::target_closed, 1);
    ok &= check_closed_with_queued_frame(Input::closed_during_map, 2);
    ok &= check_closed_on_cached_queue();
    ok &= check_closed_during_publication();
    ok &= check_closed_during_publication(true);
    ok &= check_bound_library_age();
    ok &= check_extension_thread(false);
    ok &= check_extension_thread(true);
    ok &= check_idle_refresh_replay();
    for (const auto& test : scenarios) {
        if (!check_wait_outcome(test)) { std::fprintf(stderr, "failed wait case %s\n", test.name); ok = false; }
    }
    for (uint64_t remaining : {1, 99, 100, 101, 999999, 1000000}) {
        auto ticks = current_probe::timer_ticks(5'000'000, remaining);
        if (ticks != remaining / 100) {
            std::fprintf(stderr, "timer budget=%llu requested=%llu\n", remaining, ticks * 100);
            ok = false;
        }
    }
    for (auto code : {MAA_WS_CANCELLED, MAA_WS_DEADLINE_EXCEEDED, MAA_WS_TARGET_CHANGED})
        ok &= check_preempted_interruption(code);
    ok &= check_partial_preemption(3'000'000, 0);
    ok &= check_partial_preemption(1'800'000, 1);
    ok &= check_preempted_arrival(3'000'000, MAA_WS_OK);
    ok &= check_preempted_arrival(3'000'001, MAA_WS_STALE_FRAME);
    ok &= check_native_wait(1);
    ok &= check_native_wait(5'000'000);
    ok &= check_future_native_recovery(false);
    ok &= check_future_native_recovery(true);
    ok &= check_missing_native_time();
    ok &= check_strict_native_read_error(Input::timestamp_throws, MAA_WS_STALE_FRAME,
        MAA_WS_STAGE_CAPTURE, MAA_WS_STAGE_CAPTURE, "SystemRelativeTime", E_UNEXPECTED);
    ok &= check_strict_native_read_error(Input::timestamp_denied, MAA_WS_PERMISSION_DENIED,
        MAA_WS_STAGE_CAPTURE, MAA_WS_STAGE_CAPTURE, "SystemRelativeTime", E_ACCESSDENIED);
    ok &= check_strict_native_read_error(Input::timestamp_device_removed, MAA_WS_CAPTURE_FAILED,
        MAA_WS_STAGE_CAPTURE, MAA_WS_STAGE_CAPTURE, "SystemRelativeTime", DXGI_ERROR_DEVICE_REMOVED);
    ok &= check_strict_native_read_error(Input::surface_unexpected, MAA_WS_CAPTURE_FAILED,
        MAA_WS_STAGE_CAPTURE, MAA_WS_STAGE_CAPTURE, "Surface", E_UNEXPECTED);
    ok &= check_invalid_native_timestamp_with_cache(0);
    ok &= check_invalid_native_timestamp_with_cache(-1);
    ok &= check_duplicate_after_expiry();
    ok &= check_bound_idle_identity();
    ok &= check_idle_operation_isolation(false);
    ok &= check_idle_operation_isolation(true);
    ok &= check_native_age_and_refresh(true);
    if (!check_native_age_and_refresh(false)) {
        std::fputs("FramePool duplicate/refresh native age check failed\n", stderr);
        ok = false;
    }
    ok &= check_idle_refresh_failure(Input::target_closed, MAA_WS_TARGET_CHANGED, "closed", S_OK, true);
    ok &= check_idle_refresh_failure(Input::map_denied, MAA_WS_PERMISSION_DENIED, "Map", E_ACCESSDENIED, false);
    ok &= check_idle_refresh_failure(Input::device_removed, MAA_WS_CAPTURE_FAILED, "device was lost", DXGI_ERROR_DEVICE_REMOVED, true);
    ok &= check_replay_policy();
    ok &= check_close_while_validating_replay();
    if (ok) std::puts("FramePool readback, lifecycle and background replay checks passed.");
    return ok ? 0 : 1;
}
