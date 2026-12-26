#include "CaptureInternal.hpp"
#include "maa-capture/Windows/SafeDXGI.hpp"
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
#include "maa-capture/Windows/ForegroundUtils.h"
#endif

#include <array>
#include <cstdio>
#include <cstdlib>

// Compile the real monitor backend below with synthetic DXGI/D3D objects.
// Source resolution is also synthetic; the shared sample and cache path is not.
namespace {
constexpr uintptr_t monitor_id = 1;
constexpr char monitor_key[] = "offline-dxgi";
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
constexpr uintptr_t window_id = 42;
constexpr char window_key[] = "offline-dxgi-roi";

// Any native HWND call added to the ROI path must get an offline replacement.
BOOL offline_get_client_rect(HWND hwnd, RECT* rect) {
    if (reinterpret_cast<uintptr_t>(hwnd) != window_id) std::abort();
    *rect = {0, 0, 1, 1};
    return TRUE;
}
BOOL offline_client_to_screen(HWND hwnd, POINT* point) {
    if (reinterpret_cast<uintptr_t>(hwnd) != window_id || point->x || point->y) std::abort();
    return TRUE;
}
bool offline_foreground(HWND hwnd) {
    if (reinterpret_cast<uintptr_t>(hwnd) != window_id) std::abort();
    return true;
}
#endif

struct Session {
    int acquired = 0, released = 0, unmapped = 0;
    int staging_released = 0, duplication_released = 0, context_released = 0, device_released = 0;
    bool held = false, resource_ref = false, texture_ref = false, mapped = false;
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
    bool release_uncertain = false;
#endif
};

struct Inputs {
    bool idle = false;
    unsigned char blue = 11;
    BOOL masked = TRUE;
    int64_t present_ticks = 0;
    HRESULT map_result = S_OK, release_result = S_OK;
    mws::CaptureOperation* expire_after_acquire = nullptr;
} inputs;

struct Texture {
    Session& session;
    bool staging;
    unsigned char bgra[4] {};
    void GetDesc(D3D11_TEXTURE2D_DESC* desc) { *desc = {}; desc->Width = desc->Height = 1; }
    void Release() {
        if (staging) {
            if (session.mapped) std::abort();
            ++session.staging_released;
        } else {
            if (!session.texture_ref) std::abort();
            session.texture_ref = false;
        }
    }
};

struct Context {
    Session& session;
    void CopyResource(Texture* dst, Texture*) {
        const unsigned char color[] {inputs.blue, 27, 81, 255};
        std::memcpy(dst->bgra, color, sizeof(color));
    }
    HRESULT Map(Texture* texture, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE* out) {
        if (FAILED(inputs.map_result)) return inputs.map_result;
        session.mapped = true;
        out->pData = texture->bgra;
        out->RowPitch = sizeof(texture->bgra);
        return S_OK;
    }
    void Unmap(Texture* texture, UINT) {
        if (!session.mapped) std::abort();
        session.mapped = false;
        ++session.unmapped;
        std::memset(texture->bgra, 0, sizeof(texture->bgra));
    }
    void Release() { ++session.context_released; }
};

struct Device {
    Session& session;
    Texture staging {session, true};
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, Texture** out) {
        *out = &staging;
        return S_OK;
    }
    HRESULT GetDeviceRemovedReason() { return S_OK; }
    void Release() { ++session.device_released; }
};

struct Resource {
    Session& session;
    Texture raw {session, false};
    HRESULT QueryInterface(int, void** out) {
        session.texture_ref = true;
        *out = &raw;
        return S_OK;
    }
    void Release() {
        if (!session.resource_ref) std::abort();
        session.resource_ref = false;
    }
};

struct Duplication {
    Session& session;
    Resource resource {session};
    HRESULT AcquireNextFrame(UINT poll, DXGI_OUTDUPL_FRAME_INFO* info, Resource** out) {
        if (session.duplication_released || session.held || session.resource_ref || session.texture_ref) std::abort();
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
        if (session.release_uncertain) std::abort();
#endif
        if (inputs.idle) {
            Sleep(poll); // Mimic a polled DXGI wait without touching the desktop.
            return DXGI_ERROR_WAIT_TIMEOUT;
        }
        ++session.acquired;
        session.held = session.resource_ref = true;
        info->ProtectedContentMaskedOut = inputs.masked;
        info->LastPresentTime.QuadPart = inputs.present_ticks;
        *out = &resource;
        if (inputs.expire_after_acquire) inputs.expire_after_acquire->deadline_ns = 0;
        return S_OK;
    }
    HRESULT ReleaseFrame() {
        if (!session.held || session.mapped || session.duplication_released) std::abort();
        session.held = false;
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
        // Failed return does not prove frame ownership was relinquished.
        session.release_uncertain = FAILED(inputs.release_result);
#endif
        ++session.released;
        return inputs.release_result;
    }
    void Release() {
        if (session.held || session.mapped || session.resource_ref || session.texture_ref) std::abort();
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
        session.release_uncertain = false;
#endif
        ++session.duplication_released;
    }
};

struct NativeSession {
    Session state;
    Device device {state};
    Context context {state};
    Duplication duplication {state};
};
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
std::array<NativeSession, 3> sessions {};
#else
std::array<NativeSession, 2> sessions {};
#endif
size_t created = 0;
int factory_refs = 0, adapter_refs = 0, output_refs = 0;

struct Output {
    HRESULT GetDesc(DXGI_OUTPUT_DESC* desc) {
        *desc = {};
        desc->Monitor = reinterpret_cast<HMONITOR>(monitor_id);
        desc->AttachedToDesktop = TRUE;
        desc->Rotation = DXGI_MODE_ROTATION_IDENTITY;
        desc->DesktopCoordinates = {0, 0, 1, 1};
        return S_OK;
    }
    HRESULT QueryInterface(int, void** out) { ++output_refs; *out = this; return S_OK; }
    HRESULT DuplicateOutput(Device*, Duplication** out) {
        *out = &sessions[created - 1].duplication;
        return S_OK;
    }
    void Release() { if (--output_refs < 0) std::abort(); }
};
struct Adapter {
    Output output;
    HRESULT EnumOutputs(UINT index, Output** out) {
        if (index) return DXGI_ERROR_NOT_FOUND;
        ++output_refs;
        *out = &output;
        return S_OK;
    }
    void Release() { if (--adapter_refs < 0) std::abort(); }
};
struct Factory {
    Adapter adapter;
    HRESULT EnumAdapters(UINT index, Adapter** out) {
        if (index) return DXGI_ERROR_NOT_FOUND;
        ++adapter_refs;
        *out = &adapter;
        return S_OK;
    }
    void Release() { if (--factory_refs < 0) std::abort(); }
};
HRESULT create_factory(int, void** out) {
    static Factory factory;
    ++factory_refs;
    *out = &factory;
    return S_OK;
}
HRESULT create_device(Adapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
                      Device** device, D3D_FEATURE_LEVEL*, Context** context) {
    if (created == sessions.size()) std::abort();
    auto& session = sessions[created++];
    *device = &session.device;
    *context = &session.context;
    return S_OK;
}
} // namespace

#define ID3D11Texture2D Texture
#define ID3D11Device Device
#define ID3D11DeviceContext Context
#define IDXGIResource Resource
#define IDXGIOutputDuplication Duplication
#define IDXGIOutput1 Output
#define IDXGIOutput Output
#define IDXGIAdapter Adapter
#define IDXGIFactory1 Factory
#define CreateDXGIFactory1 create_factory
#define D3D11CreateDevice create_device
#define __uuidof(type) 0
#include "../source/Windows/DesktopDupScreencap.cpp"
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
#define ensure_foreground_with_cooldown offline_foreground
#define GetClientRect offline_get_client_rect
#define ClientToScreen offline_client_to_screen
#include "../source/Windows/DesktopDupWindowScreencap.cpp"
#undef ClientToScreen
#undef GetClientRect
#undef ensure_foreground_with_cooldown
#endif
#undef __uuidof
#undef D3D11CreateDevice
#undef CreateDXGIFactory1
#undef IDXGIFactory1
#undef IDXGIAdapter
#undef IDXGIOutput
#undef IDXGIOutput1
#undef IDXGIOutputDuplication
#undef IDXGIResource
#undef ID3D11DeviceContext
#undef ID3D11Device
#undef ID3D11Texture2D

bool mws::detail::resolve_source(const CaptureTarget& target, MaaWSFrameInfo& info, uint64_t&, MaaWSError&) {
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
    if (target.type == MAA_WS_TARGET_WINDOW) {
        if (target.window_id != window_id) std::abort();
        info = {};
        info.struct_size = sizeof(info);
        info.target_type = MAA_WS_TARGET_WINDOW;
        info.scope = MAA_WS_SCOPE_WINDOW;
        info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
        info.native_id = window_id;
        info.layout_before = 1;
        info.pixel_width = info.pixel_height = 1;
        info.desktop_rect = {0, 0, 1, 1};
        info.valid_fields = MAA_WS_VALID_IDENTITY | MAA_WS_VALID_GEOMETRY | MAA_WS_VALID_MONITOR;
        info.monitor.native_id = monitor_id;
        info.monitor.desktop_rect = info.desktop_rect;
        copy_text(info.source_key, window_key);
        return true;
    }
#endif
    if (target.type != MAA_WS_TARGET_MONITOR || std::strcmp(target.source_key, monitor_key)) std::abort();
    info = {};
    info.struct_size = sizeof(info);
    info.target_type = MAA_WS_TARGET_MONITOR;
    info.scope = MAA_WS_SCOPE_SCREEN;
    info.pixel_semantics = MAA_WS_PIXELS_NATIVE;
    info.native_id = monitor_id;
    info.layout_before = 1;
    info.pixel_width = info.pixel_height = 1;
    info.desktop_rect = {0, 0, 1, 1};
    copy_text(info.source_key, monitor_key);
    return true;
}

// If the offline resolver is ever bypassed, fail rather than query a display.
std::optional<std::vector<MaaWSMonitorInfo>> mws::detail::platform_monitors(MaaWSError&) { std::abort(); }
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
#include "windows_manager_access.hpp"
// Keep Manager's builtin factory in the same translation unit as the DXGI type
// substitutions, so it sees the very same class definitions as the backend.
#include "../source/ScreencapMgr.cpp"
// Link only the production manager, sampling code and DXGI path. The synthetic
// HWND is never passed to a window API; unexpected use of another backend aborts.
namespace mws {
PseudoMinimizeHelper::PseudoMinimizeHelper(HWND hwnd) : hwnd_(hwnd) {}
PseudoMinimizeHelper::~PseudoMinimizeHelper() = default;
bool PseudoMinimizeHelper::validate_window() { return reinterpret_cast<uintptr_t>(hwnd_) == window_id; }
bool PseudoMinimizeHelper::logically_minimized(HWND) { std::abort(); }
bool PseudoMinimizeHelper::start() { std::abort(); }
bool PseudoMinimizeHelper::stop() { std::abort(); }
bool PseudoMinimizeHelper::ensure_not_minimized() { std::abort(); }
std::optional<Image> GdiScreencap::capture_image() { std::abort(); }
std::optional<Image> ScreenDCScreencap::capture_image() { std::abort(); }
std::optional<Image> PrintWindowScreencap::capture_image() { std::abort(); }
}
#else
// No native age policy is enabled; DXGI sample timestamps still use real QPC frequency.
uint64_t mws::detail::qpc_now_ns() noexcept { std::abort(); }
#endif

namespace {
bool check(bool condition, const char* description) {
    if (!condition) std::fprintf(stderr, "FAIL: %s\n", description);
    return condition;
}

bool pixel(const mws::CaptureFrame& frame, unsigned char blue) {
    const unsigned char bgr[] {blue, 27, 81};
    return frame.image.cols == 1 && frame.image.rows == 1 && frame.image.channels() == 3 &&
        std::memcmp(frame.image.data, bgr, sizeof(bgr)) == 0;
}

bool native_error(const MaaWSError& error, HRESULT hr, const char* step) {
    return error.code == MAA_WS_CAPTURE_FAILED && error.stage == MAA_WS_STAGE_CAPTURE &&
        error.method == MAA_WS_METHOD_DXGI_DESKTOP_DUP && error.native_code == hr &&
        !std::strcmp(error.native_domain, "HRESULT") && std::strstr(error.message, step);
}

bool released_session(const Session& session) {
    return session.staging_released == 1 && session.duplication_released == 1 &&
        session.context_released == 1 && session.device_released == 1;
}

bool access_lost_does_not_publish() {
    LARGE_INTEGER frequency {};
    if (!check(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0, "QPC frequency")) return false;
    mws::DesktopDupScreencap capture(mws::CaptureTarget::monitor(monitor_key), MAA_WS_METHOD_DXGI_DESKTOP_DUP, true);
    inputs.present_ticks = frequency.QuadPart;
    const auto seed = capture.screencap();
    if (!check(seed && pixel(*seed, 11) && seed->sample.flags == MAA_WS_SAMPLE_NEW && seed->sample.session_id &&
               seed->sample.native_sampled_at_ns == 1'000'000'000 && seed->sample.native_clock == MAA_WS_NATIVE_CLOCK_WINDOWS_QPC &&
               seed->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED, "publish seed frame")) return false;

    inputs.idle = true;
    const auto replay = capture.screencap();
    bool ok = check(replay && pixel(*replay, 11) && replay->sample.flags == MAA_WS_SAMPLE_REUSED &&
                    replay->sample.sample_id == seed->sample.sample_id && replay->sample.session_id == seed->sample.session_id,
                    "control: timeout replays the seed before loss");

    inputs.idle = false;
    inputs.blue = 22;
    inputs.masked = FALSE;
    inputs.present_ticks = 2 * frequency.QuadPart;
    inputs.release_result = DXGI_ERROR_ACCESS_LOST;
    const auto failed = capture.screencap();
    ok &= check(!failed, "ReleaseFrame ACCESS_LOST must not publish the copied frame");
    ok &= check(native_error(capture.last_error(), DXGI_ERROR_ACCESS_LOST, "ReleaseFrame"), "surface ReleaseFrame HRESULT");
    ok &= check(released_session(sessions[0].state), "tear down the old session before returning");
    ok &= check(!capture.validate_pending_frame(*seed) && capture.last_error().code == MAA_WS_TARGET_CHANGED,
                "reject a retained pending sample from the old session");

    inputs.idle = true;
    inputs.release_result = S_OK;
    const auto idle = capture.screencap();
    ok &= check(!idle && capture.last_error().code == MAA_WS_TIMEOUT, "no cache replay after loss (seed or rejected frame)");

    inputs.idle = false;
    inputs.blue = 33;
    inputs.present_ticks = 3 * frequency.QuadPart;
    const auto recovered = capture.screencap();
    ok &= check(recovered && pixel(*recovered, 33) && recovered->sample.flags == MAA_WS_SAMPLE_NEW &&
                recovered->sample.session_id != seed->sample.session_id && recovered->sample.sample_id == seed->sample.sample_id + 1 &&
                recovered->sample.native_sampled_at_ns == 3'000'000'000 &&
                recovered->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_NOT_REPORTED_MASKED,
                "reconnect publishes a new sample in a new session without consuming an ID on loss");
    capture.inactive();
    ok &= check(pixel(*seed, 11) && seed->sample.native_sampled_at_ns == 1'000'000'000 &&
                seed->sample.protected_content_status == MAA_WS_PROTECTED_CONTENT_MASKED,
                "already delivered seed remains independent after teardown and reconnect");
    const auto& old = sessions[0].state;
    const auto& fresh = sessions[1].state;
    ok &= check(created == 2 && released_session(old) && released_session(fresh) &&
                old.acquired == 2 && old.released == 2 && old.unmapped == 2 &&
                fresh.acquired == 1 && fresh.released == 1 && fresh.unmapped == 1,
                "each acquisition releases and unmaps exactly once across both sessions");
    return ok;
}

bool release_does_not_replace_first_error(bool deadline) {
    inputs = {};
    for (auto& session : sessions) session.state = {};
    created = 0;
    mws::DesktopDupScreencap capture(mws::CaptureTarget::monitor(monitor_key), MAA_WS_METHOD_DXGI_DESKTOP_DUP, true);
    const auto seed = capture.screencap();
    if (!check(seed.has_value(), "seed before combined failure")) return false;

    const auto operation = std::make_shared<mws::CaptureOperation>();
    if (deadline) {
        capture.set_operation(operation);
        inputs.expire_after_acquire = operation.get();
    } else {
        inputs.map_result = E_FAIL;
    }
    inputs.release_result = DXGI_ERROR_ACCESS_LOST;
    const auto failed = capture.screencap();
    const auto error = capture.last_error();
    const auto& session = sessions[0].state;
    bool ok = check(!failed && error.stage == MAA_WS_STAGE_CAPTURE && error.method == MAA_WS_METHOD_DXGI_DESKTOP_DUP &&
                    (deadline ? error.code == MAA_WS_DEADLINE_EXCEEDED && !error.native_code && !*error.native_domain
                              : native_error(error, E_FAIL, "map")),
                    deadline ? "preserve acquisition deadline over ReleaseFrame failure" : "preserve Map HRESULT over ReleaseFrame failure");
    ok &= check(released_session(session) && session.acquired == 2 && session.released == 2 && session.unmapped == 1,
                "secondary ReleaseFrame loss still tears down the session without duplicate release or unmap");
    ok &= check(!capture.validate_pending_frame(*seed) && capture.last_error().code == MAA_WS_TARGET_CHANGED,
                "secondary ReleaseFrame loss also rejects pending frames from the old session");
    return ok;
}

#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
using namespace mws;

void reset_fixture() {
    if (factory_refs || adapter_refs || output_refs) std::abort();
    inputs = {};
    for (auto& session : sessions) session.state = {};
    created = 0;
}

bool destroyed(const Session& session, int frames) {
    return released_session(session) && !factory_refs && !adapter_refs && !output_refs &&
        !session.held && !session.release_uncertain && !session.mapped && !session.resource_ref && !session.texture_ref &&
        session.acquired == frames && session.released == frames && session.unmapped == frames;
}

struct Alternative final : ScreencapBase {
    bool available = true;
    unsigned entries = 0, releases = 0;
    std::optional<CaptureFrame> screencap() override {
        ++entries;
        if (!available) {
            error_ = capture_error(MAA_WS_CAPTURE_FAILED, MAA_WS_STAGE_CONNECT, "Offline alternative unavailable", Method_PrintWindow);
            return {};
        }
        CaptureFrame frame {Image(1, 1, 3), {}};
        uint64_t identity = 0;
        detail::resolve_source(CaptureTarget::window(window_id, MAA_WS_PLATFORM_WINDOWS), frame.source, identity, error_);
        frame.source.method = Method_PrintWindow;
        frame.image.data[0] = static_cast<unsigned char>(entries);
        frame.sample.flags = MAA_WS_SAMPLE_NEW;
        frame.sample.sample_id = entries;
        return frame;
    }
    void inactive() override { ++releases; }
};

// Separate the native ReleaseFrame result from a real failure of a Manager
// cleanup callback. The first still runs through the production backend.
struct CleanupProbe final : DesktopDupWindowScreencap {
    using DesktopDupWindowScreencap::DesktopDupWindowScreencap;
    bool fail_release = false, fail_unbind = false, destroyed_before_rollback = false;
    unsigned releases = 0, failed_unbinds = 0;
    bool release_resources() override {
        ++releases;
        if (created == 1) destroyed_before_rollback = destroyed(sessions[0].state, 1);
        const bool released = ScreencapBase::release_resources();
        if (!fail_release) return released;
        error_ = capture_error(MAA_WS_PERMISSION_DENIED, MAA_WS_STAGE_CONNECT, "Offline rollback failed", method_);
        return false;
    }
    void set_operation(std::shared_ptr<CaptureOperation> operation) override {
        if (!operation && fail_unbind) {
            ++failed_unbinds;
            throw 1;
        }
        ScreencapBase::set_operation(std::move(operation));
    }
};

struct CleanupLog {
    static inline std::string message;
    decltype(g_log_sink) previous = g_log_sink;
    CleanupLog() {
        message.clear();
        g_log_sink = [](LogLevel, const std::string& text) {
            if (text.starts_with("event=manager_cleanup_failed")) message = text;
        };
    }
    ~CleanupLog() { g_log_sink = previous; }
    bool preserved(const char* action) const {
        return message.find(std::string("action=") + action + " ") != std::string::npos &&
            message.find("primary_preserved=1") != std::string::npos;
    }
};

CaptureOptions manager_options(bool fixed = false) {
    CaptureOptions options {CaptureTarget::window(window_id, MAA_WS_PLATFORM_WINDOWS),
                            Method_DXGI_DesktopDup_Window | (fixed ? 0 : Method_PrintWindow)};
    options.policy.flags = MAA_WS_POLICY_DXGI_CACHE;
    return options;
}

bool manager_release_error(const MaaWSError& error, HRESULT hr) {
    return error.code == MAA_WS_CAPTURE_FAILED && error.stage == MAA_WS_STAGE_CAPTURE &&
        error.method == Method_DXGI_DesktopDup_Window && error.native_code == hr &&
        !std::strcmp(error.native_domain, "HRESULT") && std::strstr(error.message, "ReleaseFrame");
}

bool fixed_connect_release_failure() {
    reset_fixture();
    CleanupLog log;
    ScreencapMgr manager(manager_options(true));
    inputs.release_result = DXGI_ERROR_ACCESS_LOST;
    bool ok = check(!manager.connect() && manager_release_error(manager.last_error(), DXGI_ERROR_ACCESS_LOST),
                    "fixed connect fails with the DXGI ReleaseFrame capture error");
    ok &= check(!manager.connected() && manager.selected_unit_name().empty() && !manager.screencap() &&
                manager.last_error().code == MAA_WS_INVALID_STATE, "fixed connect leaves no pending delivery");
    ok &= check(created == 1 && destroyed(sessions[0].state, 1) && !ScreencapMgrTestAccess::cleanup_failed(manager) &&
                log.message.empty(), "fixed connect destroys the failed session without poisoning Manager");
    inputs.release_result = S_OK;
    inputs.blue = 33;
    if (!check(manager.connect(), "explicit retry on the same fixed Manager")) return false;
    const auto frame = manager.screencap();
    return ok & check(created == 2 && frame && frame->source.frame_id == 1 && frame->sample.sample_id == 1 && pixel(*frame, 33) &&
                      frame->sample.flags == (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING),
                      "fixed reconnect delivers only the new pending sample");
}

bool selection_release_failure(bool fail_rollback) {
    reset_fixture();
    CleanupLog log;
    auto options = manager_options();
    ScreencapMgr manager(options);
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    const auto alternative = std::make_shared<Alternative>();
    units.at(method_name(Method_PrintWindow)) = alternative;
    const auto dxgi = std::make_shared<CleanupProbe>(options.target, true);
    dxgi->fail_release = fail_rollback;
    units.at(method_name(Method_DXGI_DesktopDup_Window)) = dxgi;
    inputs.release_result = DXGI_ERROR_ACCESS_LOST;
    const bool connected = manager.connect();
    bool ok = check(created == 1 && dxgi->releases == 1 && dxgi->destroyed_before_rollback && destroyed(sessions[0].state, 1),
                    "DXGI destroys the failed native session before Manager starts candidate rollback");
    if (fail_rollback) {
        ok &= check(!connected && !manager.connected() && manager.selected_unit_name().empty() &&
                    manager_release_error(manager.last_error(), DXGI_ERROR_ACCESS_LOST) &&
                    ScreencapMgrTestAccess::cleanup_failed(manager) && log.preserved("release"),
                    "Manager rollback failure preserves the DXGI primary error and diagnoses cleanup separately");
        ok &= check(!manager.connect() && manager.last_error().code == MAA_WS_INVALID_STATE,
                    "failed rollback bars explicit reconnect");
        manager.inactive();
        return ok & check(dxgi->releases == 1 && alternative->entries == 0 && alternative->releases == 0,
                          "failed rollback never retries release or touches the alternative");
    }
    ok &= check(connected && manager.selected_unit_name() == method_name(Method_PrintWindow) &&
                !ScreencapMgrTestAccess::cleanup_failed(manager) && log.message.empty(),
                "selection can continue with the authorized alternative after DXGI teardown");
    const auto frame = manager.screencap();
    return ok & check(frame && frame->source.method == Method_PrintWindow && frame->source.frame_id == 1 &&
                      frame->sample.flags == (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING) &&
                      frame->sample.sample_id == 2 && frame->image.data[0] == 2 && alternative->entries == 2 &&
                      alternative->releases == 1, "publish the alternative's formal pending sample, not either trial sample");
}

bool selected_release_failure(HRESULT hr, bool fail_unbind = false) {
    reset_fixture();
    CleanupLog log;
    auto options = manager_options();
    ScreencapMgr manager(options);
    auto& units = ScreencapMgrTestAccess::build_and_access_units(manager);
    const auto alternative = std::make_shared<Alternative>();
    alternative->available = false;
    units.at(method_name(Method_PrintWindow)) = alternative;
    std::shared_ptr<CleanupProbe> faulty;
    if (fail_unbind) {
        faulty = std::make_shared<CleanupProbe>(options.target, true);
        units.at(method_name(Method_DXGI_DesktopDup_Window)) = faulty;
    }
    if (!check(manager.connect() && manager.selected_unit_name() == method_name(Method_DXGI_DesktopDup_Window), "select DXGI")) return false;
    const auto seed = manager.screencap();
    if (!check(created == 2 && seed && pixel(*seed, 11) && seed->source.frame_id == 1 &&
               seed->sample.flags == (MAA_WS_SAMPLE_NEW | MAA_WS_SAMPLE_CONNECT_PENDING), "deliver the retained formal DXGI seed")) return false;
    alternative->available = true;
    inputs.blue = 22;
    inputs.release_result = hr;
    if (faulty) faulty->fail_unbind = true;
    const auto failed = manager.screencap();
    bool ok = check(!failed && manager_release_error(manager.last_error(), hr) && created == 2 && destroyed(sessions[1].state, 2),
                    "formal capture rejects ReleaseFrame failure and destroys old native session before returning");
    if (fail_unbind) {
        ok &= check(!manager.connected() && manager.selected_unit_name().empty() &&
                    ScreencapMgrTestAccess::cleanup_failed(manager) && log.preserved("unbind"),
                    "actual unbind failure disconnects Manager without masking ReleaseFrame");
        ok &= check(!manager.connect() && manager.last_error().code == MAA_WS_INVALID_STATE,
                    "failed unbind bars explicit reconnect");
        manager.inactive();
        return ok & check(faulty->failed_unbinds == 1 && faulty->releases == 2 && alternative->entries == 1,
                          "failed unbind stops the selected provider once without trying the alternative");
    }
    ok &= check(manager.connected() && manager.selected_unit_name() == method_name(Method_DXGI_DesktopDup_Window) &&
                !ScreencapMgrTestAccess::cleanup_failed(manager) && log.message.empty() && alternative->entries == 1,
                "ordinary capture error neither poisons Manager nor calls the now-healthy alternative");
    if (!ok) return false;
    inputs.blue = 33;
    inputs.release_result = S_OK;
    const auto recovered = manager.screencap();
    return check(created == 3 && recovered && pixel(*recovered, 33) && pixel(*seed, 11) &&
                 recovered->source.method == Method_DXGI_DesktopDup_Window && recovered->source.frame_id == 2 &&
                 recovered->sample.flags == MAA_WS_SAMPLE_NEW && recovered->sample.sample_id == seed->sample.sample_id + 1 &&
                 recovered->sample.session_id != seed->sample.session_id && alternative->entries == 1,
                 "next capture uses the same method and a new session, without delivering failed pixels or consuming IDs");
}
#endif
} // namespace

int main() {
#ifdef MWS_TEST_DXGI_RELEASE_MANAGER
    bool ok = fixed_connect_release_failure();
    ok &= selection_release_failure(false);
    ok &= selection_release_failure(true);
    ok &= selected_release_failure(DXGI_ERROR_ACCESS_LOST);
    ok &= selected_release_failure(E_FAIL);
    ok &= selected_release_failure(DXGI_ERROR_ACCESS_LOST, true);
    if (ok) std::puts("DXGI ReleaseFrame Manager: fixed retry, selection rollback, same-method recovery and cleanup failure checks passed");
#else
    bool ok = access_lost_does_not_publish();
    ok &= release_does_not_replace_first_error(false);
    ok &= release_does_not_replace_first_error(true);
    if (ok) std::puts("DXGI ReleaseFrame ACCESS_LOST publication, recovery and first-error checks passed");
#endif
    return ok ? 0 : 1;
}
