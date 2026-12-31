#include "GPlatform/Diagnostics/Diagnostics.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

using namespace GPlatform::Diagnostics;

namespace {
class BlockingSink final : public ILogSink {
public:
    DiagnosticResult<void> Write(const LogRecord&) override {
        std::unique_lock<std::mutex> lock(mutex_);
        ++writes_;
        entered_ = true;
        condition_.notify_all();
        condition_.wait(lock, [&] { return released_; });
        return {};
    }

    DiagnosticResult<void> Flush() override { return {}; }

    bool WaitUntilEntered() {
        std::unique_lock<std::mutex> lock(mutex_);
        return condition_.wait_for(lock, std::chrono::seconds(5),
                                   [&] { return entered_; });
    }

    void Release() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            released_ = true;
        }
        condition_.notify_all();
    }

    int Writes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return writes_;
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    bool entered_{false};
    bool released_{false};
    int writes_{0};
};
}

int main() {
    Logger logger;
    auto sink = std::make_shared<BlockingSink>();

    const auto added = logger.AddSink(sink);
    assert(added);
    const auto started = logger.Start();
    assert(started);

    const bool firstAccepted = logger.Log(
        DiagnosticSeverity::Info, "sink-lifecycle", "in-flight-record");
    assert(firstAccepted);

    const bool entered = sink->WaitUntilEntered();
    if (!entered) {
        sink->Release();
        (void)logger.Stop();
        assert(entered && "worker did not enter the blocking sink");
        return 1;
    }

    // Removal while Write is in flight must not invalidate the worker's
    // shared ownership snapshot, and must exclude later records.
    const auto removed = logger.RemoveSink(sink);
    assert(removed);

    const bool secondAccepted = logger.Log(
        DiagnosticSeverity::Info, "sink-lifecycle", "after-removal-record");
    assert(secondAccepted);

    sink->Release();
    const auto flushed = logger.Flush();
    assert(flushed);

    const auto stats = logger.Statistics();
    assert(sink->Writes() == 1);
    assert(stats.accepted == 2);
    assert(stats.written == 2);
    assert(stats.queued == 0);

    const auto removedAgain = logger.RemoveSink(sink);
    assert(!removedAgain);
    const auto stopped = logger.Stop();
    assert(stopped);
    return 0;
}
