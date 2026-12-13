// Fixed upstream conversion helper with fake CoreVideo and minimal Mat/cvtColor.
// Runs on Windows: no Apple frameworks or real pixel buffer is involved.
#include <cstddef>
#include <cstdio>
#include <stdexcept>

struct PixelBuffer { unsigned char bytes[4] = { 10, 20, 30, 40 }; int format = 1; };
struct Sample { PixelBuffer* pixels; };
using CMSampleBufferRef = Sample*;
using CVImageBufferRef = PixelBuffer*;
static int lock_result, locks, unlocks, addresses, conversions;
static bool throw_conversion;
constexpr int kCVPixelBufferLock_ReadOnly = 1;
CVImageBufferRef CMSampleBufferGetImageBuffer(CMSampleBufferRef sample) { return sample->pixels; }
int CVPixelBufferLockBaseAddress(CVImageBufferRef, int) { ++locks; return lock_result; }
int CVPixelBufferUnlockBaseAddress(CVImageBufferRef, int) { ++unlocks; return 0; }
void* CVPixelBufferGetBaseAddress(CVImageBufferRef p) { ++addresses; return p->bytes; }
size_t CVPixelBufferGetWidth(CVImageBufferRef) { return 1; }
size_t CVPixelBufferGetHeight(CVImageBufferRef) { return 1; }
size_t CVPixelBufferGetBytesPerRow(CVImageBufferRef) { return 4; }
#define CV_8UC4 4
namespace cv {
constexpr int COLOR_BGRA2BGR = 1;
struct Mat {
    unsigned char* source = nullptr;
    bool populated = false;
    unsigned char bgr[3] {};
    Mat() = default;
    Mat(int, int, int, void* data, size_t) : source(static_cast<unsigned char*>(data)) {}
};
void cvtColor(const Mat& raw, Mat& result, int) {
    ++conversions;
    if (throw_conversion) throw std::runtime_error("injected conversion failure");
    for (int i = 0; i < 3; ++i) result.bgr[i] = raw.source[i];
    result.populated = true;
}
}
#include "mac_sample_extracted.inc"

bool run(bool has_pixels, int format, int result) {
    PixelBuffer pixels; pixels.format = format;
    Sample sample { has_pixels ? &pixels : nullptr };
    lock_result = result; locks = unlocks = addresses = conversions = 0;
    auto image = image_from_sample_buffer(&sample);
    std::printf("pixels=%d format=%d lock_result=%d locks=%d addresses=%d conversions=%d unlocks=%d populated=%d bgr=%d,%d,%d\n",
        has_pixels, format, result, locks, addresses, conversions, unlocks, image.populated,
        image.bgr[0], image.bgr[1], image.bgr[2]);
    if (!has_pixels) return !image.populated && !locks && !addresses && !conversions && !unlocks;
    return image.populated && locks == 1 && addresses == 1 && conversions == 1 && unlocks == 1 &&
        image.bgr[0] == 10 && image.bgr[1] == 20 && image.bgr[2] == 30;
}
bool run_exception() {
    PixelBuffer pixels;
    Sample sample { &pixels };
    lock_result = locks = unlocks = addresses = conversions = 0;
    throw_conversion = true;
    bool caught = false;
    try { image_from_sample_buffer(&sample); }
    catch (const std::runtime_error&) { caught = true; }
    throw_conversion = false;
    std::printf("injected_conversion_exception caught=%d locks=%d conversions=%d unlocks=%d\n",
        caught, locks, conversions, unlocks);
    return caught && locks == 1 && conversions == 1 && unlocks == 0;
}
int main() {
    return run(false, 1, 0) && run(true, 1, 0) && run(true, 1, -1) && run(true, 2, 0) && run_exception() ? 0 : 1;
}
