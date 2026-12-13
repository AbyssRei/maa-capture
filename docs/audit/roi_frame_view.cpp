// Synthetic desktop pixels exercise the actual Image ROI and exported frame view.
#include "maa-capture/CaptureTypes.hpp"
#include "maa-capture/MaaWSCustomScreencap.h"
#include <cstdio>
#include <cstring>

int main() {
    mws::Image desktop(2, 4, 3);
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 4; ++x)
        std::memset(desktop.data + y * desktop.step + x * 3, 10 * y + x, 3);
    mws::CaptureFrame frame { desktop.roi(1, 0, 2, 2), {}, {} };
    MaaWSImageView view {}; view.struct_size = sizeof(view);
    if (!MaaWSFrameGetImage(&frame, &view)) return 1;
    std::printf("roi=%ux%u step=%llu size=%llu pixels=", view.width, view.height,
        static_cast<unsigned long long>(view.step), static_cast<unsigned long long>(view.data_size));
    for (uint64_t i = 0; i < view.data_size; i += 3) std::printf("%u ", unsigned(view.data[i]));
    std::printf("\n");
    auto last_via_iterator = (frame.image.end<mws::Pixel3>() - 1)->b;
    auto last_via_coordinates = frame.image.at<mws::Pixel3>(1, 1).b;
    std::printf("last_iterator=%u last_coordinates=%u\n", unsigned(last_via_iterator), unsigned(last_via_coordinates));
    const bool exposed = view.step == 12 && view.data_size == 18 && view.data[6] == 3 && view.data[9] == 10;
    const bool iterator_diff = last_via_iterator == 10 && last_via_coordinates == 12;
    frame.image = frame.image.clone();
    MaaWSImageView compact {}; compact.struct_size = sizeof(compact);
    if (!MaaWSFrameGetImage(&frame, &compact)) return 1;
    const bool clone_is_compact = compact.step == 6 && compact.data_size == 12 && compact.data[6] == 11;
    // Backing allocation has two guard bytes after the logical six-byte image;
    // this observes an overwrite without writing outside the actual allocation.
    unsigned char storage[8] {0, 0, 0, 0, 0, 0, 0xee, 0xee};
    auto destination = mws::Image::wrap(1, 2, 3, storage, 6);
    mws::Image source(1, 2, 4);
    std::memset(source.data, 0x7b, 8);
    source.copy_to(destination);
    const bool logical_overwrite = storage[6] == 0x7b && storage[7] == 0x7b;
    std::printf("copy_4ch_to_3ch guard=%02x,%02x\n", storage[6], storage[7]);
    std::printf("clone_step=%llu clone_size=%llu %s\n", static_cast<unsigned long long>(compact.step),
        static_cast<unsigned long long>(compact.data_size), exposed && iterator_diff && clone_is_compact && logical_overwrite ? "PASS" : "FAIL");
    return exposed && iterator_diff && clone_is_compact && logical_overwrite ? 0 : 1;
}
