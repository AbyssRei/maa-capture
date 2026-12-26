#include "maa-capture/Image.hpp"

#include <array>
#include <chrono>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <string_view>

#if defined(MWS_IMAGE_EVIDENCE_PRODUCER)
#include <windows.h> // RECT only; no Win32 calls
#include "framepool_image_evidence_extracted.inc"
#define PROBE_API __declspec(dllexport)
#else
// The consumer intentionally sees only the installed Image.hpp and the test ABI.
#define PROBE_API __declspec(dllimport)
#endif

namespace {
using mws::Image;

void require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::abort();
    }
}

struct AllocationStats
{
    std::size_t attempts = 0;
    std::size_t bytes = 0;
    std::size_t live = 0;
};

// One single-threaded recorder per binary. Keep successful pointers until their
// actual deallocation, even after stop() or a release in the other module.
struct AllocationProbe
{
    bool active = false;
    std::size_t fail_at = 0;
    AllocationStats stats;
    std::array<void*, 16> pointers {};

    void start(std::size_t fail)
    {
        require(!active && stats.live == 0, "allocation probe has unfinished work");
        stats = {};
        fail_at = fail;
        active = true;
    }

    void before_allocate()
    {
        if (active && ++stats.attempts == fail_at) throw std::bad_alloc();
    }

    void record(void* ptr, std::size_t bytes)
    {
        if (active) {
            require(stats.live < pointers.size(), "allocation probe is full");
            pointers[stats.live++] = ptr;
            stats.bytes += bytes;
        }
    }

    void release(void* ptr) noexcept
    {
        for (std::size_t i = 0; i < stats.live; ++i) {
            if (ptr == pointers[i]) {
                pointers[i] = pointers[--stats.live];
                break;
            }
        }
    }
};

constinit AllocationProbe allocation;

void* allocate(std::size_t bytes, std::size_t alignment = 0)
{
    allocation.before_allocate();
    const auto size = bytes ? bytes : 1;
    auto* ptr = alignment ? _aligned_malloc(size, alignment) : std::malloc(size);
    if (!ptr) throw std::bad_alloc();
    allocation.record(ptr, bytes);
    return ptr;
}

void deallocate(void* ptr, bool aligned = false) noexcept
{
    allocation.release(ptr);
    if (aligned) _aligned_free(ptr);
    else std::free(ptr);
}
} // namespace

// Link this source separately into both modules; none of these replacements is
// exported by the producer. Test only, never link them into maa-capture.
void* operator new(std::size_t size) { return allocate(size); }
void* operator new[](std::size_t size) { return allocate(size); }
void* operator new(std::size_t size, std::align_val_t align) { return allocate(size, static_cast<std::size_t>(align)); }
void* operator new[](std::size_t size, std::align_val_t align) { return allocate(size, static_cast<std::size_t>(align)); }
void operator delete(void* ptr) noexcept { deallocate(ptr); }
void operator delete[](void* ptr) noexcept { deallocate(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { deallocate(ptr); }
void operator delete[](void* ptr, std::size_t) noexcept { deallocate(ptr); }
void operator delete(void* ptr, std::align_val_t) noexcept { deallocate(ptr, true); }
void operator delete[](void* ptr, std::align_val_t) noexcept { deallocate(ptr, true); }
void operator delete(void* ptr, std::size_t, std::align_val_t) noexcept { deallocate(ptr, true); }
void operator delete[](void* ptr, std::size_t, std::align_val_t) noexcept { deallocate(ptr, true); }

extern "C" {
PROBE_API void mws_evidence_start(std::size_t fail_at);
PROBE_API void mws_evidence_stop();
PROBE_API void mws_evidence_stats(AllocationStats* stats);
PROBE_API void mws_evidence_make(Image* image, int rows, int cols);
PROBE_API bool mws_evidence_try_attach(Image* image);
PROBE_API bool mws_evidence_try_clone(const Image* source, Image* destination);
PROBE_API const void* mws_evidence_identity(const Image* image);
PROBE_API void mws_evidence_hold(const Image* original, const Image* clone);
PROBE_API void mws_evidence_drop_original();
PROBE_API void mws_evidence_drop_clone();
}

namespace {
bool try_clone(const Image& source, Image& destination)
{
    try {
        destination = source.clone();
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}
} // namespace

#if defined(MWS_IMAGE_EVIDENCE_PRODUCER)
namespace {
using mws::detail::FramePoolImageEvidence;
constexpr RECT dwm {-12, -4, 82, 54};
constexpr RECT window {-15, -8, 86, 60};
Image held_original;
Image held_clone;

bool same_rect(const RECT& a, const RECT& b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}
} // namespace

void mws_evidence_start(std::size_t fail_at) { allocation.start(fail_at); }
void mws_evidence_stop() { allocation.active = false; }
void mws_evidence_stats(AllocationStats* stats) { *stats = allocation.stats; }
void mws_evidence_make(Image* image, int rows, int cols)
{
    *image = Image(rows, cols, 4);
    std::memset(image->data, 27, image->readable_span());
}

bool mws_evidence_try_attach(Image* image)
{
    try {
        FramePoolImageEvidence::attach(*image, { dwm, window });
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool mws_evidence_try_clone(const Image* source, Image* destination) { return try_clone(*source, *destination); }

const void* mws_evidence_identity(const Image* image)
{
    const auto evidence = FramePoolImageEvidence::get(*image);
    if (evidence) {
        require(evidence->dwm && same_rect(*evidence->dwm, dwm), "DWM rectangle changed");
        require(evidence->window && same_rect(*evidence->window, window), "window rectangle changed");
    }
    return evidence.get(); // Identity only; caller must keep an owning Image alive.
}

void mws_evidence_hold(const Image* original, const Image* clone)
{
    held_original = *original;
    held_clone = *clone;
}
void mws_evidence_drop_original() { held_original = {}; }
void mws_evidence_drop_clone() { held_clone = {}; }
#else
namespace {
AllocationStats dll_stats()
{
    AllocationStats stats;
    mws_evidence_stats(&stats);
    return stats;
}

const void* evidence_id(const Image& image) { return mws_evidence_identity(&image); }

void check_pixels(const Image& image, int x, int y, int cols, int rows)
{
    require(!image.empty() && image.rows == rows && image.cols == cols && image.channels() == 4, "unexpected image shape");
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols * 4; ++c) {
            require(image.data[static_cast<std::size_t>(r) * image.step + c] == (y + r) * 31 + x * 4 + c,
                "pixel mismatch");
        }
    }
}

void lifetime(bool dll_last, bool clone_first)
{
    Image original;
    mws_evidence_start(0);
    mws_evidence_make(&original, 4, 7);
    require(mws_evidence_try_attach(&original), "DLL attach failed");
    for (int r = 0; r < original.rows; ++r) {
        for (int c = 0; c < original.cols * 4; ++c) original.data[r * original.step + c] = static_cast<std::uint8_t>(r * 31 + c);
    }
    const auto* id = evidence_id(original);
    require(id, "no producer evidence");

    allocation.start(0);
    auto roi = original.roi(1, 1, 3, 2);
    Image copy = roi;
    require(allocation.stats.attempts == 0, "ROI or shallow copy allocated");
    require(roi.data == original.data + original.step + 4 && copy.data == roi.data && roi.step == original.step,
        "ROI and copy must share pixels");
    require(evidence_id(copy) == id && !evidence_id(original.roi(7, 0, 1, 1)), "view evidence mismatch");
    original = {};
    check_pixels(copy, 1, 1, 3, 2);
    require(evidence_id(roi) == id, "ROI lost ownership when root image was released");

    Image host_clone = roi.clone();
    allocation.active = false;
    Image dll_clone;
    require(mws_evidence_try_clone(&host_clone, &dll_clone), "DLL clone failed");
    mws_evidence_stop();
    require(evidence_id(host_clone) == id && evidence_id(dll_clone) == id, "evidence identity lost crossing modules");
    require(host_clone.step == 12 && dll_clone.step == 12 && host_clone.data != copy.data && dll_clone.data != host_clone.data,
        "clone must independently own packed pixels");
    check_pixels(host_clone, 1, 1, 3, 2);
    check_pixels(dll_clone, 1, 1, 3, 2);
    host_clone.data[0] = 237;
    check_pixels(copy, 1, 1, 3, 2);
    check_pixels(dll_clone, 1, 1, 3, 2);

    mws_evidence_hold(&roi, &host_clone);
    dll_clone = {}; // Host releases a second DLL-created clone.
    roi = {};
    if (dll_last) {
        copy = {};
        host_clone = {};
    } else {
        mws_evidence_drop_original();
        mws_evidence_drop_clone();
        require(evidence_id(copy) == id && host_clone.data[0] == 237, "host copies did not retain both buffers");
    }
    const auto original_live = dll_stats().live;
    const auto clone_live = allocation.stats.live;
    require(original_live > 1 && clone_live > 0, "surviving module did not retain both buffers");
    const auto drop_original = [&] {
        if (dll_last) mws_evidence_drop_original();
        else copy = {};
    };
    const auto drop_clone = [&] {
        if (dll_last) mws_evidence_drop_clone();
        else host_clone = {};
    };
    if (clone_first) {
        drop_clone();
        require(dll_stats().live == original_live && allocation.stats.live == 0, "original did not survive clone destruction");
        if (!dll_last) require(evidence_id(copy) == id, "original buffer lost evidence after clone release");
        drop_original();
    } else {
        drop_original();
        // The clone retains only the single DLL evidence payload, not the DLL pixels.
        require(dll_stats().live == 1 && allocation.stats.live == clone_live, "clone retained original pixels or dropped evidence early");
        if (!dll_last) require(evidence_id(host_clone) == id, "clone lost evidence after original release");
        drop_clone();
    }
    require(dll_stats().live == 0 && allocation.stats.live == 0, "allocation leaked in cross-module release");
}

void report(const char* name, const AllocationStats& stats)
{
    std::printf("%s: %zu allocations, %zu requested bytes\n", name, stats.attempts, stats.bytes);
}

std::size_t faults_attach()
{
    Image plain;
    mws_evidence_start(0);
    mws_evidence_make(&plain, 4, 7);
    mws_evidence_stop();
    report("DLL plain image", dll_stats());
    plain = {};
    plain = Image(4, 7, 4);
    const auto* pixels = plain.data;
    plain.data[0] = 81;
    mws_evidence_start(0);
    require(mws_evidence_try_attach(&plain), "reference attach failed");
    mws_evidence_stop();
    const auto stats = dll_stats();
    report("DLL attach only", stats);
    require(stats.attempts > 0, "attach allocations not observed");
    require(plain.data == pixels && plain.data[0] == 81 && evidence_id(plain), "attach changed pixel storage");
    plain = {};
    require(dll_stats().live == 0, "successful attach leaked");

    for (bool tagged : { false, true }) {
        for (std::size_t fail = 1; fail <= stats.attempts; ++fail) {
            Image image(4, 7, 4);
            image.data[0] = 81;
            if (tagged) require(mws_evidence_try_attach(&image), "attach setup failed");
            const auto* before = image.data;
            const auto* id = evidence_id(image);
            require((id != nullptr) == tagged, "attach setup produced wrong evidence");
            mws_evidence_start(fail);
            const bool attached = mws_evidence_try_attach(&image);
            mws_evidence_stop();
            require(!attached && dll_stats().attempts == fail && dll_stats().live == 0, "attach failure did not roll back allocations");
            require(image.data == before && !image.empty() && image.data[0] == 81 && evidence_id(image) == id,
                "failed attach changed input image or previous evidence");
        }
    }
    return stats.attempts;
}

std::size_t faults_clone(bool in_dll, bool tagged)
{
    Image source;
    mws_evidence_make(&source, 4, 7);
    if (tagged) require(mws_evidence_try_attach(&source), "clone setup attach failed");
    if (in_dll) source = source.clone(); // Reverse direction: producer clones a consumer-built control block.
    const auto* id = evidence_id(source);
    require((id != nullptr) == tagged, "clone setup produced wrong evidence");
    const auto run = [&](std::size_t fail, Image& result) {
        if (in_dll) mws_evidence_start(fail);
        else allocation.start(fail);
        const bool okay = in_dll ? mws_evidence_try_clone(&source, &result) : try_clone(source, result);
        if (in_dll) mws_evidence_stop();
        else allocation.active = false;
        return okay;
    };
    const auto stats = [&] { return in_dll ? dll_stats() : allocation.stats; };
    Image result;
    require(run(0, result) && stats().attempts > 0, "clone allocations not observed");
    require(!result.empty() && result.data != source.data && result.data[0] == 27 && evidence_id(result) == id,
        "successful clone did not preserve pixels/evidence");
    const auto count = stats().attempts;
    report(in_dll ? (tagged ? "DLL tagged clone" : "DLL plain clone") : (tagged ? "EXE tagged clone" : "EXE plain clone"), stats());
    result = {};
    require(stats().live == 0, "successful clone leaked");

    for (std::size_t fail = 1; fail <= count; ++fail) {
        Image sentinel(1, 1, 4);
        sentinel.data[0] = 91;
        const auto* before = sentinel.data;
        const auto* source_data = source.data;
        require(!run(fail, sentinel) && stats().attempts == fail && stats().live == 0, "clone failure leaked or was not injected");
        require(sentinel.data == before && !sentinel.empty() && sentinel.data[0] == 91 && !evidence_id(sentinel),
            "failed clone replaced existing destination");
        require(source.data == source_data && !source.empty() && source.data[0] == 27 && evidence_id(source) == id,
            "failed clone changed source or evidence");
    }
    return count;
}

// Time separately with counting/fault injection off. Observe both ends of the
// copy without measuring evidence queries or console I/O in the inner loop.
double sample_clone(const Image& source, int iterations)
{
    std::size_t checksum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) {
        auto clone = source.clone();
        checksum += clone.data[0] + clone.data[clone.step * clone.rows - 1];
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    require(checksum == 54u * static_cast<std::size_t>(iterations), "clone benchmark checksum failed");
    return std::chrono::duration<double, std::nano>(elapsed).count() / iterations;
}

void benchmark(int rows, int cols, int iterations)
{
    Image plain;
    Image tagged;
    mws_evidence_make(&plain, rows, cols);
    mws_evidence_make(&tagged, rows, cols);
    require(mws_evidence_try_attach(&tagged), "benchmark attach failed");
    sample_clone(plain, iterations / 10);
    sample_clone(tagged, iterations / 10);
    std::array<double, 7> plain_results {};
    std::array<double, 7> tagged_results {};
    for (std::size_t i = 0; i < plain_results.size(); ++i) {
        if (i % 2 == 0) {
            plain_results[i] = sample_clone(plain, iterations);
            tagged_results[i] = sample_clone(tagged, iterations);
        } else {
            tagged_results[i] = sample_clone(tagged, iterations);
            plain_results[i] = sample_clone(plain, iterations);
        }
    }
    std::sort(plain_results.begin(), plain_results.end());
    std::sort(tagged_results.begin(), tagged_results.end());
    const auto mid = plain_results.size() / 2;
    std::printf("EXE clone %dx%d BGRA, median of 7 x %d: plain %.1f ns/op, tagged %.1f ns/op\n",
        cols, rows, iterations, plain_results[mid], tagged_results[mid]);
}
} // namespace

int main(int argc, char** argv)
{
    require(argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--benchmark"), "usage: [--benchmark]");
    for (bool dll_last : { false, true }) {
        for (bool clone_first : { false, true }) lifetime(dll_last, clone_first);
    }
    const auto attach_failures = 2 * faults_attach(); // Each allocation with and without previous evidence.
    std::size_t clone_failures = 0;
    for (bool in_dll : { false, true }) {
        for (bool tagged : { false, true }) clone_failures += faults_clone(in_dll, tagged);
    }
    std::printf("PASS: 4 release orders, %zu attach and %zu clone bad_alloc injections\n", attach_failures, clone_failures);
    if (argc == 2) {
        benchmark(16, 16, 100'000);
        benchmark(720, 1280, 160);
    }
}
#endif
