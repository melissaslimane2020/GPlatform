#include "GPlatform/Diagnostics/Tracing/Tracer.hpp"

#include <atomic>
#include <cassert>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

int main()
{
    using GPlatform::Diagnostics::Tracer;

    constexpr std::size_t workerCount = 8;
    constexpr std::size_t spansPerWorker = 400;
    constexpr std::size_t totalSpans = workerCount * spansPerWorker;
    constexpr std::size_t retainedCapacity = 64;

    Tracer tracer(retainedCapacity);
    std::atomic<std::size_t> completed{0};
    std::atomic<bool> workerFailure{false};
    std::vector<std::thread> workers;
    workers.reserve(workerCount);

    for (std::size_t worker = 0; worker < workerCount; ++worker)
    {
        workers.emplace_back([&, worker]
        {
            for (std::size_t index = 0; index < spansPerWorker; ++index)
            {
                auto span = tracer.StartSpan(
                    "worker-" + std::to_string(worker) + "-" + std::to_string(index));
                if (!span || !span->context.Valid())
                {
                    workerFailure.store(true, std::memory_order_relaxed);
                    continue;
                }

                if (!tracer.EndSpan(span))
                {
                    workerFailure.store(true, std::memory_order_relaxed);
                    continue;
                }
                completed.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    for (auto& worker : workers)
        worker.join();

    assert(!workerFailure.load(std::memory_order_relaxed));
    assert(completed.load(std::memory_order_relaxed) == totalSpans);

    const auto snapshot = tracer.Snapshot();
    assert(snapshot.size() == retainedCapacity);
    assert(tracer.Capacity() == retainedCapacity);
    assert(tracer.DroppedSpans() == totalSpans - retainedCapacity);

    std::unordered_set<std::string> retainedSpanIds;
    retainedSpanIds.reserve(snapshot.size());
    for (const auto& span : snapshot)
    {
        assert(span.IsEnded());
        assert(span.context.Valid());
        assert(retainedSpanIds.insert(span.context.spanId).second);
    }

    // Multiple callers may race to end one span, but exactly one transition
    // from active to ended may be accepted and retained by the tracer.
    Tracer singleEndTracer(4);
    auto sharedSpan = singleEndTracer.StartSpan("single-end-race");
    constexpr std::size_t endCallers = 12;
    std::atomic<std::size_t> successfulEnds{0};
    workers.clear();
    for (std::size_t index = 0; index < endCallers; ++index)
    {
        workers.emplace_back([&]
        {
            if (singleEndTracer.EndSpan(sharedSpan))
                successfulEnds.fetch_add(1, std::memory_order_relaxed);
        });
    }
    for (auto& worker : workers)
        worker.join();

    assert(successfulEnds.load(std::memory_order_relaxed) == 1);
    assert(sharedSpan->IsEnded());
    const auto singleEndSnapshot = singleEndTracer.Snapshot();
    assert(singleEndSnapshot.size() == 1);
    assert(singleEndSnapshot.front().name == "single-end-race");

    // Clear resets both retained data and the ring-buffer drop accounting.
    singleEndTracer.Clear();
    assert(singleEndTracer.Snapshot().empty());
    assert(singleEndTracer.DroppedSpans() == 0);
    auto afterClear = singleEndTracer.StartSpan("after-clear");
    const bool afterClearEnded = singleEndTracer.EndSpan(afterClear);
    assert(afterClearEnded);
    assert(singleEndTracer.Snapshot().size() == 1);
    assert(singleEndTracer.DroppedSpans() == 0);

    // The public capacity contract clamps zero to one rather than creating
    // a zero-sized ring whose EndSpan path could divide by zero.
    Tracer minimumCapacityTracer(0);
    assert(minimumCapacityTracer.Capacity() == 1);
    auto minimumCapacitySpan = minimumCapacityTracer.StartSpan("minimum-capacity");
    const bool minimumCapacityEnded = minimumCapacityTracer.EndSpan(minimumCapacitySpan);
    assert(minimumCapacityEnded);
    assert(minimumCapacityTracer.Snapshot().size() == 1);

    return 0;
}
