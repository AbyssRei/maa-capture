// Exact cooldown functions; clocks, HWNDs and activation are simulated.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>

using DWORD = uint32_t;
using HWND = void*;
static std::atomic<int> activations = 0;
static std::atomic<DWORD> clock_value = 0;
static std::mutex gate_mutex;
static std::condition_variable gate;
static bool older_observed = false, release_older = false;
static thread_local bool is_older_thread = false;
static bool IsWindow(HWND window) { return window != nullptr; }
static HWND GetForegroundWindow() { return nullptr; }
static void ensure_foreground_and_topmost(HWND) { ++activations; }
static DWORD GetTickCount() {
    const DWORD sampled = clock_value.load();
    if (is_older_thread) {
        std::unique_lock lock(gate_mutex);
        older_observed = true; gate.notify_all();
        gate.wait(lock, [] { return release_older; });
    }
    return sampled;
}
#include "foreground_cooldown_extracted.inc"

template<class F> bool sequential(const char* name, F invoke) {
    activations = 0; clock_value = 1000;
    invoke(reinterpret_cast<HWND>(1));
    clock_value = 1200;
    invoke(reinterpret_cast<HWND>(2));
    std::printf("%s sequential activations=%d\n", name, activations.load());
    return activations == 1;
}
template<class F> bool delayed_clock(const char* name, F invoke) {
    activations = 0; clock_value = 1000;
    { std::lock_guard lock(gate_mutex); older_observed = false; release_older = false; }
    std::thread older([&] { is_older_thread = true; invoke(reinterpret_cast<HWND>(1)); });
    { std::unique_lock lock(gate_mutex); gate.wait(lock, [] { return older_observed; }); }
    clock_value = 1200;
    invoke(reinterpret_cast<HWND>(2)); // Completes before the older caller touches the shared variable.
    { std::lock_guard lock(gate_mutex); release_older = true; }
    gate.notify_all(); older.join();
    std::printf("%s earlier clock delayed: activations=%d\n", name, activations.load());
    return activations == 2;
}
int main() {
    return sequential("upstream", upstream_seq::ensure_foreground_with_cooldown) &&
           sequential("local", local_seq::ensure_foreground_with_cooldown) &&
           delayed_clock("upstream", upstream_order::ensure_foreground_with_cooldown) &&
           delayed_clock("local", local_order::ensure_foreground_with_cooldown) ? 0 : 1;
}
