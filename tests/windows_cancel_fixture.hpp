#pragma once
#include "maa-capture/CaptureControl.hpp"

namespace mws {
struct CaptureCancellationTestAccess {
    static void arm(CaptureOperation& op) {
        op.epoch = 2;
        op.cancellation = std::make_shared<CaptureCancellation>();
        op.cancellation->state_.store(op.epoch);
    }
};
}
