#include "maa-capture/Logger.h"

#include <cstdlib>
#include <exception>
#include <new>
#include <stdexcept>
#include <string_view>

namespace
{
    constexpr int terminate_exit = 86;
    std::size_t allocation_failure_min_size = 0;
    int failed_allocations = 0;
    int sink_calls = 0;
    bool received_expected_log = false;

    void throwing_sink(mws::LogLevel, const std::string&)
    {
        ++sink_calls;
        throw std::runtime_error("log sink failed");
    }

    void recording_sink(mws::LogLevel level, const std::string& message)
    {
        ++sink_calls;
        received_expected_log = level == mws::LogLevel::Warn && message == "value=ff\n";
    }

    int check_recovery(int expected_calls)
    {
        mws::g_log_sink = nullptr;
        LogError << "disabled sink";

        mws::g_log_sink = &recording_sink;
        LogWarn << "value=" << std::hex << 255 << std::endl;
        return sink_calls == expected_calls && received_expected_log ? 0 : 2;
    }

    struct ThrowingValue {};

    std::ostream& operator<<(std::ostream& stream, ThrowingValue)
    {
        stream << "partial";
        throw std::runtime_error("log insertion failed");
    }

    std::ostream& throwing_manipulator(std::ostream& stream)
    {
        stream << "partial";
        throw std::runtime_error("log manipulator failed");
    }
}

// Restrict allocation faults to explicit probes in this standalone process.
// Replace array new as well: MSVC's string buffer allocates via new[].
void* operator new(std::size_t size)
{
    if (allocation_failure_min_size != 0 && size >= allocation_failure_min_size) {
        ++failed_allocations;
        throw std::bad_alloc {};
    }
    if (void* storage = std::malloc(size == 0 ? 1 : size)) {
        return storage;
    }
    throw std::bad_alloc {};
}

void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* storage) noexcept { std::free(storage); }
void operator delete[](void* storage) noexcept { ::operator delete(storage); }
void operator delete(void* storage, std::size_t) noexcept { ::operator delete(storage); }
void operator delete[](void* storage, std::size_t) noexcept { ::operator delete[](storage); }

int main(int argc, char** argv)
{
    std::set_terminate([] { std::_Exit(terminate_exit); });
    if (argc != 2) {
        return 3;
    }

    const std::string_view scenario = argv[1];
    if (scenario == "sink") {
        mws::g_log_sink = &throwing_sink;
        LogInfo << "throwing sink";
        return sink_calls == 1 ? check_recovery(2) : 1;
    }

    mws::g_log_sink = &recording_sink;
    try {
        if (scenario == "insertion") {
            LogInfo << "prefix " << ThrowingValue {} << " suffix";
        }
        else if (scenario == "manipulator") {
            LogInfo << "prefix " << throwing_manipulator << " suffix";
        }
        else if (scenario == "allocation" || scenario == "output") {
            constexpr char long_message[] = "This message is deliberately longer than an inline string buffer can hold.";
            if (scenario == "allocation") {
                allocation_failure_min_size = 1;
                LogInfo << long_message;
            }
            else {
                auto log = LogInfo;
                log << long_message;
                // Arm after insertion and allow smaller allocations: MSVC Debug's
                // str() creates an iterator proxy in a noexcept string constructor.
                // Fail the character buffer for the actual message copy instead.
                allocation_failure_min_size = sizeof(long_message);
            }
            allocation_failure_min_size = 0;
            if (failed_allocations == 0) {
                return 5;
            }
        }
        else {
            return 3;
        }
    }
    catch (...) {
        return 4;
    }
    return check_recovery(1);
}
