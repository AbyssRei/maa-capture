// Models the synchronization patterns, not ScreenCaptureKit or dispatch itself.
#include <chrono>
#include <condition_variable>
#include <future>
#include <iostream>
#include <mutex>
#include <semaphore>
#include <thread>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
struct State { std::mutex mutex; std::condition_variable ready; bool done = false; };

bool callback_after_wait_starts() {
    State state;
    std::unique_lock lock(state.mutex);
    std::thread callback([&] {
        std::lock_guard guard(state.mutex);
        std::this_thread::sleep_for(300ms); // stands in for conversion under lock
        state.done = true;
        state.ready.notify_one();
    });
    const auto start = Clock::now();
    bool result = state.ready.wait_for(lock, 50ms, [&] { return state.done; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    lock.unlock();
    callback.join();
    std::cout << "condition_variable: result=" << result << " elapsed_ms=" << elapsed.count() << '\n';
    return result && elapsed >= 200ms;
}

bool callback_before_wait_starts() {
    State state;
    std::promise<void> acquired;
    auto acquired_future = acquired.get_future();
    std::thread callback([&] {
        std::lock_guard guard(state.mutex);
        acquired.set_value();
        std::this_thread::sleep_for(300ms);
        state.done = true;
        state.ready.notify_one();
    });
    acquired_future.wait();
    const auto start = Clock::now();
    std::unique_lock lock(state.mutex);
    bool result = state.ready.wait_for(lock, 50ms, [&] { return state.done; });
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    lock.unlock();
    callback.join();
    std::cout << "initial_mutex: result=" << result << " elapsed_ms=" << elapsed.count() << '\n';
    return result && elapsed >= 200ms;
}

bool semaphore_control() {
    std::binary_semaphore ready(0);
    std::thread callback([&] { std::this_thread::sleep_for(300ms); ready.release(); });
    const auto start = Clock::now();
    bool result = ready.try_acquire_for(50ms);
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    callback.join();
    std::cout << "semaphore_control: result=" << result << " elapsed_ms=" << elapsed.count() << '\n';
    return !result && elapsed < 250ms;
}

int main() {
    const bool a = callback_after_wait_starts();
    const bool b = callback_before_wait_starts();
    const bool c = semaphore_control();
    std::cout << (a && b && c ? "PASS" : "FAIL") << '\n';
    return a && b && c ? 0 : 1;
}
