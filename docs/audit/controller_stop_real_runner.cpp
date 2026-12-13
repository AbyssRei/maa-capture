// The exact fixed upstream header is compiled with minimal logger/config/base shims.
// Private access is exposed only to inspect the completion marker in this probe.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <thread>
#include <utility>
#include "Common/Conf.h"
#include "MaaUtils/Logger.h"
#include "MaaUtils/NonCopyable.hpp"
#define private public
#include "AsyncRunner_fixed.hpp"
#undef private

using MaaCtrlId = int64_t;
constexpr MaaCtrlId MaaInvalidId = 0;
enum MaaStatus { MaaStatus_Invalid = 0 };
namespace cv { struct Mat {}; }
struct Action { enum class Type { screencap }; Type type; };
struct FakeControl {
    std::promise<void>& started;
    std::future<void>& resume;
    std::atomic_bool finished {false};
    bool screencap(cv::Mat&) { started.set_value(); resume.wait(); finished = true; return true; }
};
struct ControllerAgent {
    std::unique_ptr<upstream_async::AsyncRunner<Action>> action_runner_;
    std::shared_ptr<FakeControl> control_unit_;
    std::set<MaaCtrlId> focus_ids_;
    std::mutex focus_ids_mutex_;
    bool need_to_stop_ = false, released_input = false;
    int processed = 0;
    MaaStatus status(MaaCtrlId) const;
    MaaStatus wait(MaaCtrlId) const;
    MaaCtrlId post_screencap();
    MaaCtrlId post(Action);
    MaaCtrlId focus_id(MaaCtrlId);
    bool handle_screencap();
    void post_stop();
    bool check_stop() { return true; }
    bool postproc_screenshot(cv::Mat&) { ++processed; return true; }
    void auto_release_pressed() { released_input = true; }
};
#include "controller_stop_extracted.inc"

bool normal_control() {
    using namespace std::chrono_literals;
    upstream_async::AsyncRunner<int> runner([](auto, auto) { return true; });
    runner.post(1);
    auto second = runner.post(2);
    std::atomic_bool done {false};
    std::thread waiter([&] { runner.wait(second); done = true; });
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (!done && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    bool returned = done.load();
    runner.release(); waiter.join();
    std::printf("real upstream control: second=%lld returned_before_release=%d\n", static_cast<long long>(second), returned);
    return returned;
}

int main() {
    using namespace std::chrono_literals;
    std::promise<void> started, resume;
    auto began = started.get_future(); auto resume_event = resume.get_future();
    ControllerAgent controller;
    controller.control_unit_ = std::shared_ptr<FakeControl>(new FakeControl { started, resume_event });
    controller.action_runner_ = std::make_unique<upstream_async::AsyncRunner<Action>>(
        [&](auto, auto) { return controller.handle_screencap(); });
    auto& runner = *controller.action_runner_;
    auto first = controller.post_screencap();
    if (began.wait_for(2s) != std::future_status::ready) std::_Exit(2);
    auto cleared = controller.post_screencap();
    controller.post_stop();
    auto running_status = controller.wait(first);
    bool finished_after_wait = controller.control_unit_->finished;
    auto before_status = controller.wait(cleared);
    long long after_clear;
    { std::lock_guard lock(runner.compl_mutex_); after_clear = runner.compl_id_; }
    auto status_after_clear = runner.status(cleared);
    resume.set_value();
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    long long after_completion = 0;
    do {
        { std::lock_guard lock(runner.compl_mutex_); after_completion = runner.compl_id_; }
        if (after_completion == first && !runner.running()) break;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    if (after_completion != first || runner.running()) std::_Exit(3);
    std::promise<void> wait_started;
    auto waiting = wait_started.get_future();
    std::atomic_bool done {false};
    std::thread waiter([&] { wait_started.set_value(); controller.wait(cleared); done = true; });
    if (waiting.wait_for(2s) != std::future_status::ready) std::_Exit(4);
    std::this_thread::sleep_for(200ms);
    bool returned = done.load();
    runner.release(); waiter.join();
    std::printf("real runner/screenshot methods: first=%lld cleared=%lld active_wait_status=%d active_finished_after_wait=%d processed=%d clear_marker=%lld completed_marker=%lld cleared_status=%d returned_before_release=%d returned_after_release=%d stop=%d release_input=%d\n",
        static_cast<long long>(first), static_cast<long long>(cleared), static_cast<int>(running_status),
        finished_after_wait, controller.processed, after_clear, after_completion,
        static_cast<int>(status_after_clear), returned, done.load(), controller.need_to_stop_, controller.released_input);
    return first == 1 && cleared == 2 && after_clear == cleared && after_completion == first &&
        status_after_clear == upstream_async::AsyncRunner<Action>::Status::invalid && before_status == MaaStatus_Invalid &&
        running_status == MaaStatus_Invalid && !finished_after_wait && controller.processed == 1 &&
        controller.need_to_stop_ && controller.released_input && !returned && done && normal_control() ? 0 : 1;
}
