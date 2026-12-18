/* Standalone consumer for the R06 baseline, NOT a production extension header. */
#include <maa-capture/MaaWSCustomScreencap.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
void print_cpp_layout(void);

typedef struct PolicyTrial {
    MaaWSAdvancedCapturePolicy base;
    uint64_t native_age_ns;
} PolicyTrial;
_Static_assert(sizeof(MaaWSAdvancedCapturePolicy) == 48 && offsetof(PolicyTrial, native_age_ns) == 48, "policy prefix");
_Static_assert(sizeof(PolicyTrial) == 56 && sizeof(MaaWSFrameSampleInfo) == 56, "x64 sizes");
_Static_assert(offsetof(MaaWSFrameSampleInfo, native_sampled_at_ns) == 40 &&
               offsetof(MaaWSFrameSampleInfo, native_clock) == 48 &&
               offsetof(MaaWSFrameSampleInfo, reserved) == 52, "sample layout");

static MaaWSBool capture(void* ctx, MaaWSFrameInput* out, MaaWSError* error) {
    static const uint8_t pixels[] = {1, 2, 3};
    (void)ctx; (void)error;
    out->image = (MaaWSImageView){sizeof(MaaWSImageView), 1, 1, 3, 3, 3, pixels};
    out->info.target_type = MAA_WS_TARGET_CUSTOM;
    out->info.scope = MAA_WS_SCOPE_UNKNOWN;
    strcpy(out->info.source_key, "probe");
    out->info.limitations = 8u | 16u; /* Unassigned in R06: input is not OS evidence. */
    return 1;
}

static int creation(const MaaWSCaptureOptions* options, const MaaWSAdvancedCapturePolicy* policy, uint32_t expected) {
    MaaWSError error = {sizeof(error)};
    MaaWSManagerHandle h = MaaWSManagerCreateAdvanced(options, policy, &error);
    const int created = h != NULL;
    if (created) MaaWSManagerDestroy(h);
    return created == (expected == MAA_WS_OK) && error.code == expected;
}

int main(void) {
    MaaWSRuntimeInfo runtime = {sizeof(runtime)};
    CHECK(MaaWSGetAbiVersion() == 3 && MaaWSGetRuntimeInfo(&runtime));
    CHECK(runtime.abi_version == 3 && runtime.features == MaaWSGetApiFeatures());
    printf("commit=%s ABI=3 features=0x%llx methods=0x%llx\n", runtime.commit,
           (unsigned long long)runtime.features, (unsigned long long)MaaWSManagerGetAvailableMethods());
    printf("C: options=%zu info=%zu limitations@%zu policy=%zu sample=%zu\n", sizeof(MaaWSCaptureOptions),
           sizeof(MaaWSFrameInfo), offsetof(MaaWSFrameInfo, limitations), sizeof(MaaWSAdvancedCapturePolicy), sizeof(MaaWSFrameSampleInfo));
    print_cpp_layout();
    MaaWSCaptureOptions o = {sizeof(o)};
    o.target.struct_size = sizeof(o.target);
    o.target.type = MAA_WS_TARGET_CUSTOM;
    o.target.scope = MAA_WS_SCOPE_UNKNOWN;
    strcpy(o.target.source_key, "probe");
    PolicyTrial p = {{sizeof(p.base)}, 1000};
    CHECK(creation(&o, &p.base, MAA_WS_OK)); /* 48-byte declaration ignores storage past the prefix. */
    p.base.struct_size = sizeof(p);
    CHECK(creation(&o, &p.base, MAA_WS_INVALID_ARGUMENT));
    p.base.struct_size = 47;
    CHECK(creation(&o, &p.base, MAA_WS_INVALID_ARGUMENT));
    p.base.struct_size = sizeof(p.base);
    p.base.reserved = 1;
    CHECK(creation(&o, &p.base, MAA_WS_INVALID_ARGUMENT));
    p.base.reserved = 0;
    p.base.flags = 32;
    CHECK(creation(&o, &p.base, MAA_WS_INVALID_ARGUMENT));
    p.base.flags = 0;
    p.base.max_sample_age_ns = 1;
    CHECK(creation(&o, &p.base, MAA_WS_UNSUPPORTED_OPTION));
    puts("advanced: prefix=accepted extended/short/reserved/unknown-bit=invalid custom-age=unsupported");
    MaaWSError error = {sizeof(error)};
    MaaWSManagerHandle h = MaaWSManagerCreate(&o, &error);
    CHECK(h);
    MaaWSCustomScreencapCallbacks cb = {sizeof(cb)};
    cb.screencap = capture;
    CHECK(MaaWSManagerRegisterCustomUnit(h, "probe", MAA_WS_SCOPE_UNKNOWN, 0, &cb, NULL));
    CHECK(MaaWSManagerConnect(h));
    MaaWSFrameHandle frame = NULL;
    CHECK(MaaWSManagerScreencap(h, &frame) && frame);
    MaaWSManagerInactive(h);
    MaaWSManagerInactive(h);
    MaaWSManagerDestroy(h);
    MaaWSFrameInfo info = {sizeof(info)};
    CHECK(MaaWSFrameGetInfo(frame, &info));
    printf("custom: method=%llu limitations=0x%x valid_fields=0x%x\n", (unsigned long long)info.method, info.limitations, info.valid_fields);
    CHECK(info.method == 0 && (info.limitations & 24u) == 24u);
    struct Guard { MaaWSFrameSampleInfo value; unsigned char tail[16]; } guard, before;
    for (unsigned size = 40; size <= 64; size += 24) {
        memset(&guard, 0xa5, sizeof(guard));
        guard.value.struct_size = size;
        memcpy(&before, &guard, sizeof(guard));
        CHECK(!MaaWSFrameGetSampleInfo(frame, &guard.value));
        CHECK(memcmp(&before, &guard, sizeof(guard)) == 0);
    }
    MaaWSFrameSampleInfo sample = {sizeof(sample)};
    CHECK(MaaWSFrameGetSampleInfo(frame, &sample));
    CHECK(!sample.native_clock && !sample.native_sampled_at_ns && !sample.reserved);
    MaaWSFrameDestroy(frame);
    puts("sample: 40/64 rejected unchanged, 56 accepted; retained frame OK");
    return 0;
}
