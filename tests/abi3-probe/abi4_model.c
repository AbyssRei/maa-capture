/* Proposed ABI 4 value types only. No calls into the ABI 3 SDK. */
#include <maa-capture/CaptureTypes.h>
#include <stddef.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

typedef struct {
    uint64_t flags, max_sample_age_ns, max_native_sample_age_ns;
    uint64_t connect_timeout_ns, capture_timeout_ns, first_frame_timeout_ns;
} Policy4;

typedef struct {
    uint32_t struct_size, reserved;
    MaaWSCaptureTarget target;
    uint64_t methods;
    Policy4 policy;
} Options4;

typedef struct {
    uint32_t struct_size, flags;
    uint64_t sample_id, sampled_at_ns, delivered_at_ns, session_id, native_sampled_at_ns;
    uint32_t native_clock, reserved, protected_content_status, reserved2;
} Sample4;

_Static_assert(sizeof(Policy4) == 48 && sizeof(Options4) == 880, "x64 options layout");
_Static_assert(offsetof(Options4, policy) == 832 && offsetof(Policy4, max_native_sample_age_ns) == 16, "age layout");
_Static_assert(sizeof(Sample4) == 64 && offsetof(Sample4, protected_content_status) == 56, "sample layout");
_Static_assert(offsetof(Sample4, sample_id) == 8 && offsetof(Sample4, native_sampled_at_ns) == 40, "timestamp layout");

enum { UNKNOWN = 0, NOT_REPORTED_MASKED = 1, MASKED = 2 };
static uint32_t report(uint64_t method, int builtin, int valid, int masked) {
    if (!builtin || !valid || (method != MAA_WS_METHOD_DXGI_DESKTOP_DUP &&
        method != MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW)) return UNKNOWN;
    return masked ? MASKED : NOT_REPORTED_MASKED;
}

/* Simulates the binding gate before exchanging any versioned structures. */
static int check_request(uint32_t abi, int native_age_supported, const Options4* options) {
    if (abi != 4) return MAA_WS_UNSUPPORTED_OPTION;
    if (!options || options->struct_size != sizeof(*options) || options->reserved ||
        options->target.struct_size != sizeof(options->target) || options->target.reserved ||
        (options->policy.flags & ~63ULL)) return MAA_WS_INVALID_ARGUMENT;
    if (options->policy.max_native_sample_age_ns && !native_age_supported) return MAA_WS_UNSUPPORTED_OPTION;
    return MAA_WS_OK;
}

int main(void) {
    Options4 o = {0};
    o.struct_size = sizeof(o);
    o.target.struct_size = sizeof(o.target);
    o.target.type = MAA_WS_TARGET_WINDOW;
    o.target.platform = MAA_WS_PLATFORM_WINDOWS;
    o.target.window_id = 1;
    CHECK(check_request(3, 1, NULL) == MAA_WS_UNSUPPORTED_OPTION);
    CHECK(check_request(4, 0, &o) == MAA_WS_OK);
    o.policy.max_sample_age_ns = 5000;
    o.policy.max_native_sample_age_ns = 1000;
    CHECK(check_request(4, 0, &o) == MAA_WS_UNSUPPORTED_OPTION);
    CHECK(check_request(4, 1, &o) == MAA_WS_OK && o.policy.max_sample_age_ns == 5000);
    o.struct_size = sizeof(MaaWSCaptureOptions);
    CHECK(check_request(4, 1, &o) == MAA_WS_INVALID_ARGUMENT);
    o.struct_size = sizeof(o);
    o.reserved = 1;
    CHECK(check_request(4, 1, &o) == MAA_WS_INVALID_ARGUMENT);
    o.reserved = 0;
    o.policy.flags = 64;
    CHECK(check_request(4, 1, &o) == MAA_WS_INVALID_ARGUMENT);
    CHECK(report(MAA_WS_METHOD_DXGI_DESKTOP_DUP, 1, 1, 0) == NOT_REPORTED_MASKED);
    CHECK(report(MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW, 1, 1, 1) == MASKED);
    CHECK(report(MAA_WS_METHOD_DXGI_DESKTOP_DUP, 0, 1, 1) == UNKNOWN);
    CHECK(report(MAA_WS_METHOD_DXGI_DESKTOP_DUP, 1, 0, 1) == UNKNOWN);
    CHECK(report(MAA_WS_METHOD_GDI, 1, 1, 1) == UNKNOWN);
    puts("ABI 4 offline model: options=880 policy=48 sample=64; version, age and mask checks OK");
    return 0;
}
