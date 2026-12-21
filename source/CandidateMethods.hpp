#pragma once
#include "maa-capture/ScreencapMgr.h"

namespace mws::detail {
// Keep availability distinct from policy: explicit unavailable methods must
// be reported even when another requested method would satisfy the policy.
struct CandidateMethods {
    uint64_t available, authorized, enabled;
};

inline CandidateMethods candidate_methods(const CaptureOptions& o) {
    const auto& t = o.target;
    MaaWSError e {};
    uint64_t candidates = 0;
    for (uint64_t bit = 1; bit <= Method_ScreenCaptureKit; bit <<= 1) {
        MaaWSMethodCapabilities i {};
        method_capabilities(bit, i, e);
        const bool matching = t.type == MAA_WS_TARGET_PIPEWIRE ? bit == Method_PipeWire
            : t.type == MAA_WS_TARGET_WLR ? bit == Method_Wlr : (i.scopes & target_scope(t)) != 0;
        if (i.available && matching) candidates |= bit;
    }
    const auto authorized = o.methods ? candidates & o.methods : candidates;
    uint64_t enabled = authorized;
    if (o.policy.max_native_sample_age_ns) enabled &= native_age_methods;
    if (o.policy.flags & MAA_WS_POLICY_STRICT_BACKGROUND) {
        for (uint64_t bit = 1; bit <= Method_ScreenCaptureKit; bit <<= 1) {
            if (!(enabled & bit)) continue;
            MaaWSMethodBehavior behavior {};
            if (!method_behavior(bit, behavior, e) || !(behavior.flags & MAA_WS_BEHAVIOR_NO_ACTIVATE)) enabled &= ~bit;
        }
    }
    return {candidates, authorized, enabled};
}
}
