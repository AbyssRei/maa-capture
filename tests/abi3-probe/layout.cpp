#include <maa-capture/ScreencapMgr.h>
#include <cstdio>

extern "C" void print_cpp_layout() {
    using namespace mws;
    std::printf("C++ sizeof/align: options=%zu/%zu frame=%zu/%zu manager=%zu/%zu operation=%zu/%zu\n",
                sizeof(CaptureOptions), alignof(CaptureOptions), sizeof(CaptureFrame), alignof(CaptureFrame),
                sizeof(ScreencapMgr), alignof(ScreencapMgr), sizeof(CaptureOperation), alignof(CaptureOperation));
}
