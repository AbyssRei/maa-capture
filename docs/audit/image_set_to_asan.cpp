// Isolated sanitizer probe for the public Image/Scalar interface.
#include "maa-capture/Image.hpp"
#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
    const bool safe = argc == 2 && std::string_view(argv[1]) == "--four-channels";
    if (argc > 2 || (argc == 2 && !safe)) return 64;
    mws::Scalar color(11, 22, 33);
    mws::Image image(1, 1, safe ? 4 : 5);
    image.set_to(color);
    std::printf("channels=%d first_four=%u,%u,%u,%u\n", image.channels(), image.data[0],
        image.data[1], image.data[2], image.data[3]);
    return image.data[0] == 11 && image.data[1] == 22 && image.data[2] == 33 && image.data[3] == 255 ? 0 : 1;
}
