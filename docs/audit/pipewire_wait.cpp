// Runs the exact extracted wait helpers, with a timed-wait API substitute.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <thread>

struct pw_thread_loop { int calls = 0; bool signal_during_second_wait = false; bool error = false; };
int pw_thread_loop_timed_wait(pw_thread_loop* loop, int seconds) {
    ++loop->calls;
    if (loop->error) return -EINVAL;
    if (loop->signal_during_second_wait && loop->calls == 2) {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        return 0; // An unrelated notification; predicate remains false.
    }
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    return ETIMEDOUT; // PipeWire timed_wait returns positive ETIMEDOUT, unlike timed_wait_full.
}
#include "pipewire_wait_extracted.inc"

template<class F> bool check(const char* name, F wait) {
    using namespace std::chrono;
    for (bool signal : {false, true}) {
        pw_thread_loop loop; loop.signal_during_second_wait = signal;
        auto start = steady_clock::now();
        // Deterministically put the first remaining duration below 2 seconds;
        // otherwise a coarse clock may return the exact same tick twice.
        auto pred = [first = true]() mutable {
            if (first) { first = false; std::this_thread::sleep_for(milliseconds(5)); }
            return false;
        };
        bool result = wait(&loop, 2, pred);
        auto elapsed = duration_cast<milliseconds>(steady_clock::now() - start).count();
        std::printf("%s signal=%d result=%d calls=%d elapsed_ms=%lld\n", name, signal, result, loop.calls,
                    static_cast<long long>(elapsed));
        if (result || elapsed < (signal ? 2250 : 1900) || loop.calls != (signal ? 3 : 2)) return false;
    }
    pw_thread_loop loop; loop.error = true;
    auto start = steady_clock::now();
    if (wait(&loop, 2, [] { return false; }) || loop.calls != 1) return false;
    std::printf("%s injected_negative_error_ms=%lld\n", name,
                static_cast<long long>(duration_cast<milliseconds>(steady_clock::now() - start).count()));
    return true;
}
int main() {
    auto upper = [](auto* loop, int seconds, auto pred) { return upstream_probe::loop_wait_until(loop, seconds, pred); };
    auto local = [](auto* loop, int seconds, auto pred) { return local_probe::loop_wait_until(loop, seconds, pred); };
    return check("upstream", upper) && check("local", local) ? 0 : 1;
}
