// Fixed upstream AsyncRunner methods; controlled callback and substituted state.
// No Controller, OS capture, or production object is used.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <list>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <utility>

struct ObservedCondition {
    std::condition_variable cv;
    std::atomic_bool entering_wait {false};
    void wait(std::unique_lock<std::mutex>& lock) { entering_wait = true; cv.wait(lock); }
    void notify_all() { cv.notify_all(); }
};
template<class Item> struct AsyncRunner {
    using Id = long long;
    enum class Status { pending, running, succeeded, failed };
    std::function<bool(Id, Item)> process_;
    std::list<std::pair<Id, Item>> queue_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cond_;
    std::atomic_bool running_ {false};
    Id running_id_ = 0; Item running_item_ {};
    std::shared_mutex status_mutex_;
    std::map<Id, Status> status_map_;
    Id compl_id_ = 0;
    mutable std::mutex compl_mutex_;
    mutable ObservedCondition compl_cond_;
    std::atomic_bool exit_ {false};
    inline static std::atomic<Id> cross_inst_id_ {0};
    void working(); Id post(Item, bool = false); void wait(Id) const; void clear();
};
#include "async_runner_stop_extracted.inc"

bool control() {
    using namespace std::chrono_literals;
    AsyncRunner<int> runner;
    runner.process_ = [](auto, auto) { return true; };
    std::thread worker([&] { runner.working(); });
    runner.post(1);
    auto second = runner.post(2);
    std::atomic_bool done {false};
    std::thread waiter([&] { runner.wait(second); done = true; });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!done && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    const bool returned = done.load();
    runner.exit_ = true;
    { std::lock_guard lock(runner.queue_mutex_); runner.queue_cond_.notify_all(); }
    { std::lock_guard lock(runner.compl_mutex_); runner.compl_cond_.notify_all(); }
    waiter.join(); worker.join();
    std::printf("normal_no_clear second=%lld wait_returned_before_shutdown=%d\n", second, returned);
    return returned;
}

int main() {
    using namespace std::chrono_literals;
    AsyncRunner<int> runner;
    std::promise<void> started, resume;
    auto started_event = started.get_future();
    auto resume_event = resume.get_future();
    runner.process_ = [&](auto, auto) { started.set_value(); resume_event.wait(); return true; };
    std::thread worker([&] { runner.working(); });
    auto first = runner.post(1);
    if (started_event.wait_for(2s) != std::future_status::ready) std::_Exit(2);
    auto cleared = runner.post(2);
    runner.clear();
    runner.wait(cleared); // completion marker set by clear while first callback is held
    long long after_clear;
    { std::lock_guard lock(runner.compl_mutex_); after_clear = runner.compl_id_; }
    resume.set_value();
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    long long after_completion = 0;
    do {
        { std::lock_guard lock(runner.compl_mutex_); after_completion = runner.compl_id_; }
        if (after_completion == first && !runner.running_.load()) break;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    if (after_completion != first || runner.running_.load()) std::_Exit(3);
    std::atomic_bool wait_done {false};
    std::thread waiter([&] { runner.wait(cleared); wait_done = true; });
    const auto wait_deadline = std::chrono::steady_clock::now() + 2s;
    while (!runner.compl_cond_.entering_wait && !wait_done && std::chrono::steady_clock::now() < wait_deadline)
        std::this_thread::yield();
    const bool entered_wait = runner.compl_cond_.entering_wait;
    if (entered_wait) { std::lock_guard lock(runner.compl_mutex_); } // wait released the predicate lock
    std::this_thread::sleep_for(200ms);
    const bool returned_before_shutdown = wait_done.load();
    runner.exit_ = true;
    { std::lock_guard lock(runner.queue_mutex_); runner.queue_cond_.notify_all(); }
    { std::lock_guard lock(runner.compl_mutex_); runner.compl_cond_.notify_all(); }
    waiter.join(); worker.join();
    std::printf("first=%lld cleared=%lld after_clear=%lld after_completion=%lld entered_wait=%d wait_returned_before_shutdown=%d wait_returned_after_shutdown=%d\n",
        first, cleared, after_clear, after_completion, entered_wait, returned_before_shutdown, wait_done.load());
    return first == 1 && cleared == 2 && after_clear == cleared && after_completion == first &&
        entered_wait && !returned_before_shutdown && wait_done.load() && control() ? 0 : 1;
}
