/* Offline contract model only. No exported symbols or production feature declarations. */
#include <maa-capture/MaaWSCustomScreencap.h>
#include <stddef.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

enum { REPORT = 8, MASKED = 16, UNKNOWN = 0, CLEAR_REPORT = 1, MASK_REPORT = 2 };
static int decode(int capable, const MaaWSFrameInfo* source) {
    if (!capable || source->target_type == MAA_WS_TARGET_CUSTOM ||
        (source->method != MAA_WS_METHOD_DXGI_DESKTOP_DUP && source->method != MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW) ||
        !(source->limitations & REPORT)) return UNKNOWN;
    return (source->limitations & MASKED) ? MASK_REPORT : CLEAR_REPORT;
}

/* New, separately typed entry. Embedded policy always keeps its original size. */
typedef struct TrialPolicy {
    uint32_t struct_size, reserved;
    MaaWSAdvancedCapturePolicy base;
    uint64_t max_native_age_ns;
} TrialPolicy;
_Static_assert(sizeof(TrialPolicy) == 64 && offsetof(TrialPolicy, max_native_age_ns) == 56, "trial layout");
static int check_request(int feature, int symbol, const TrialPolicy* policy) {
    if (!feature || !symbol) return MAA_WS_UNSUPPORTED_OPTION;
    if (!policy || policy->struct_size != sizeof(*policy) || policy->reserved ||
        policy->base.struct_size != sizeof(policy->base) || policy->base.reserved) return MAA_WS_INVALID_ARGUMENT;
    return MAA_WS_OK;
}

int main(void) {
    MaaWSFrameInfo info = {sizeof(info)};
    info.target_type = MAA_WS_TARGET_WINDOW;
    info.method = MAA_WS_METHOD_DXGI_DESKTOP_DUP_WINDOW;
    info.limitations = MAA_WS_LIMIT_VISIBLE_DESKTOP;
    CHECK(decode(1, &info) == UNKNOWN);
    info.limitations |= MASKED;
    CHECK(decode(1, &info) == UNKNOWN);
    info.limitations |= REPORT;
    CHECK(decode(1, &info) == MASK_REPORT && decode(0, &info) == UNKNOWN);
    info.target_type = MAA_WS_TARGET_CUSTOM;
    CHECK(decode(1, &info) == UNKNOWN);
    info.target_type = MAA_WS_TARGET_MONITOR;
    info.method = MAA_WS_METHOD_DXGI_DESKTOP_DUP;
    info.limitations = REPORT;
    CHECK(decode(1, &info) == CLEAR_REPORT);
    info.method = MAA_WS_METHOD_GDI;
    CHECK(decode(1, &info) == UNKNOWN);

    TrialPolicy p = {sizeof(p), 0, {sizeof(p.base), 0, 0, 5000}, 1000};
    CHECK(check_request(0, 0, &p) == MAA_WS_UNSUPPORTED_OPTION);
    CHECK(check_request(0, 1, &p) == MAA_WS_UNSUPPORTED_OPTION);
    CHECK(check_request(1, 0, &p) == MAA_WS_UNSUPPORTED_OPTION);
    CHECK(check_request(1, 1, &p) == MAA_WS_OK && p.base.max_sample_age_ns == 5000 && p.max_native_age_ns == 1000);
    p.struct_size = 48;
    CHECK(check_request(1, 1, &p) == MAA_WS_INVALID_ARGUMENT);
    p.struct_size = sizeof(p);
    p.reserved = 1;
    CHECK(check_request(1, 1, &p) == MAA_WS_INVALID_ARGUMENT);
    p.reserved = 0;
    p.base.struct_size = 56;
    CHECK(check_request(1, 1, &p) == MAA_WS_INVALID_ARGUMENT);
    puts("model only: DXGI report gating and opt-in policy negotiation OK");
    return 0;
}
