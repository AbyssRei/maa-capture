// Run the original AsyncRunner::working with a substituted callback and state.
// The throwing case deliberately exits the test process from its terminate handler.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

template <typename Item> struct AsyncRunner {
    using Id = long long;
    enum class Status { pending, running, succeeded, failed };
    std::function<bool(Id, Item)> process_;
    std::list<std::pair<Id, Item>> queue_;
    std::mutex queue_mutex_, compl_mutex_;
    std::condition_variable queue_cond_, compl_cond_;
    std::atomic_bool running_ {false}, exit_ {false};
    Id running_id_ = 0, compl_id_ = 0;
    Item running_item_ {};
    std::shared_mutex status_mutex_;
    std::map<Id, Status> status_map_;
    void working();
};

#include "async_runner_working_extracted.inc"

int main(int argc, char** argv) {
    const bool throwing = argc == 2 && std::string_view(argv[1]) == "--throw";
    if (argc > 2 || (argc == 2 && !throwing)) return 64;
    AsyncRunner<int> runner;
    runner.queue_.emplace_back(1, 42);
    runner.process_ = [throwing](auto, auto) -> bool {
        if (throwing) throw std::runtime_error("injected processing failure");
        return false;
    };
    std::thread worker([&] {
        std::set_terminate([] { std::fputs("terminate handler invoked\n", stderr); std::fflush(stderr); std::_Exit(73); });
        runner.working();
    });
    bool completed = false;
    {
        std::unique_lock lock(runner.compl_mutex_);
        completed = runner.compl_cond_.wait_for(lock, std::chrono::seconds(2), [&] { return runner.compl_id_ == 1; });
    }
    {
        std::lock_guard lock(runner.queue_mutex_);
        runner.exit_ = true;
        runner.queue_cond_.notify_all();
    }
    worker.join();
    const bool failed = runner.status_map_.contains(1) && runner.status_map_.at(1) == AsyncRunner<int>::Status::failed;
    std::printf("nonthrowing callback: completed=%d failed_status=%d\n", completed, failed);
    return completed && failed ? 0 : 1;
}
