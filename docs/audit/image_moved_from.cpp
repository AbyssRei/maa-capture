// Expose private storage only in this isolated audit executable. Standard
// headers are included first so the macro does not rewrite their declarations.
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <memory>
#include <limits>
#include <stdexcept>
#include <utility>
#include <iostream>
#include "maa-capture/Common.h"
#define private public
#include "maa-capture/Image.hpp"
#undef private

int main() {
    using mws::Image;
    {
        Image source(2, 2, 3);
        std::weak_ptr old_storage(source.buffer_);
        const auto original_data = source.data;
        Image destination(std::move(source));
        if (source.empty() || source.data != original_data || source.buffer_ ||
            destination.buffer_ == nullptr || destination.data != original_data) return 1;
        auto view = source.roi(0, 0, 1, 1);
        auto copy = source;
        if (view.empty() || view.buffer_ || copy.empty() || copy.buffer_) return 2;
        destination = Image();
        if (!old_storage.expired() || source.empty() || view.empty() || copy.empty()) return 3;
        // Do not dereference any stale pointer.
    }
    {
        Image source(2, 2, 3), destination(1, 1, 3);
        std::weak_ptr old_storage(source.buffer_);
        destination = std::move(source);
        if (source.empty() || source.buffer_ || destination.empty()) return 4;
        destination = Image();
        if (!old_storage.expired() || source.empty()) return 5;
    }
    {
        Image source(2, 2, 3);
        std::weak_ptr storage(source.buffer_);
        Image view = source.roi(0, 0, 1, 1);
        Image destination(std::move(source));
        destination = Image();
        if (storage.expired() || view.empty() || !view.buffer_) return 6;
        view = Image();
        if (!storage.expired()) return 7;
    }
    std::cout << "Moved-from Image remains nonempty without buffer ownership; copies and ROIs also lack ownership.\n"
                 "A view created before the move retains ownership, as a control.\n";
}
