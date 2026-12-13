// Real GDI bitmap format demonstration, independent of an actual screen/window DC.
#include "maa-capture/Windows/SafeWindows.hpp"
#include "maa-capture/Image.hpp"
#include <cstdio>
#include <cstring>

int main() {
    constexpr int width = 2, height = 1;
    const unsigned char source[] = {0,0,255, 0,255,0}; // red, green in BGR
    BITMAPINFO input_info{};
    input_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    input_info.bmiHeader.biWidth = width; input_info.bmiHeader.biHeight = -height;
    input_info.bmiHeader.biPlanes = 1; input_info.bmiHeader.biBitCount = 24; input_info.bmiHeader.biCompression = BI_RGB;
    void* input_pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &input_info, DIB_RGB_COLORS, &input_pixels, nullptr, 0);
    if (input_pixels) std::memcpy(input_pixels, source, sizeof(source));
    HDC dc = GetDC(nullptr);
    if (!bitmap || !dc) { if (bitmap) DeleteObject(bitmap); if (dc) ReleaseDC(nullptr, dc); return 1; }
    BITMAP desc{};
    if (!GetObject(bitmap, sizeof(desc), &desc)) { DeleteObject(bitmap); ReleaseDC(nullptr, dc); return 2; }
    unsigned char direct[8]; std::memset(direct, 0xee, sizeof(direct));
    LONG count = GetBitmapBits(bitmap, sizeof(direct), direct);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    unsigned char converted[8]{};
    int lines = GetDIBits(dc, bitmap, 0, height, converted, &info, DIB_RGB_COLORS);
    std::printf("bits=%u stride=%ld GetBitmapBits=%ld direct=", desc.bmBitsPixel, desc.bmWidthBytes, count);
    for (auto b : direct) std::printf("%02x", b);
    std::printf(" GetDIBits_lines=%d error=%lu converted=", lines, GetLastError());
    for (auto b : converted) std::printf("%02x", b);
    std::puts("");
    DeleteObject(bitmap); ReleaseDC(nullptr, dc);
    if (desc.bmBitsPixel != 24 || count < 6 || lines != 1) return 3;
    mws::Image raw = mws::Image::wrap(height, width, 4, direct, sizeof(direct));
    auto assumed = mws::bgra_to_bgr(raw);
    mws::Image dib = mws::Image::wrap(height, width, 4, converted, sizeof(converted));
    auto normalized = mws::bgra_to_bgr(dib);
    const unsigned char expected[] = {0,0,255,0,255,0};
    if (std::memcmp(normalized.data, expected, sizeof(expected)) || !std::memcmp(assumed.data, expected, sizeof(expected))) return 4;
    std::printf("assumed_bgr=%u,%u,%u,%u,%u,%u correct_bgr=%u,%u,%u,%u,%u,%u\n",
        assumed.data[0], assumed.data[1], assumed.data[2], assumed.data[3], assumed.data[4], assumed.data[5],
        normalized.data[0], normalized.data[1], normalized.data[2], normalized.data[3], normalized.data[4], normalized.data[5]);
    return 0;
}
