#include <GPlatform/Events/EventHistory.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace GPlatform::Events;

int main(int argc, char** argv) {
    const std::size_t count = argc > 1
        ? static_cast<std::size_t>(std::strtoull(argv[1], nullptr, 10))
        : 100000;
    if (count == 0 || count > 5000000) {
        std::cerr << "event count must be in [1,5000000]\n";
        return 2;
    }

    EventHistory history(4096);
    std::vector<std::uint64_t> appendSamples;
    appendSamples.reserve(count);

    const auto appendStart = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < count; ++i) {
        EventHistoryRecord record;
        record.context.sequence = static_cast<std::uint64_t>(i + 1);
        record.context.eventType = (i % 8 == 0) ? "history.target" : "history.other";
        record.context.source = "benchmark";
        const auto sampleStart = std::chrono::steady_clock::now();
        history.Append(std::move(record));
        appendSamples.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - sampleStart).count()));
    }
    const auto appendSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - appendStart).count();

    EventHistoryFilter filter;
    filter.eventType = "history.target";
    filter.limit = 64;
    constexpr std::size_t queryIterations = 2000;
    std::vector<std::uint64_t> querySamples;
    querySamples.reserve(queryIterations);
    std::size_t matches = 0;
    for (std::size_t i = 0; i < queryIterations; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = history.Query(filter);
        querySamples.push_back(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count()));
        matches += result.size();
    }

    const auto percentile = [](std::vector<std::uint64_t>& samples, double p) {
        std::sort(samples.begin(), samples.end());
        const auto index = static_cast<std::size_t>(p * static_cast<double>(samples.size() - 1));
        return samples[index];
    };

    const auto retained = std::min<std::size_t>(count, history.Capacity());
    const auto firstRetainedSequence = count - retained;
    std::size_t retainedTargetCount = 0;
    for (std::size_t i = firstRetainedSequence; i < count; ++i) {
        if (i % 8 == 0) {
            ++retainedTargetCount;
        }
    }
    const auto expectedMatchesPerQuery = std::min<std::size_t>(filter.limit, retainedTargetCount);

    std::cout << "records_appended=" << count
              << " retained=" << history.Size()
              << " append_events_per_second=" << static_cast<std::uint64_t>(count / appendSeconds)
              << " append_p50_ns=" << percentile(appendSamples, 0.50)
              << " append_p95_ns=" << percentile(appendSamples, 0.95)
              << " query_p50_ns=" << percentile(querySamples, 0.50)
              << " query_p95_ns=" << percentile(querySamples, 0.95)
              << " query_matches_total=" << matches << '\n';
    return history.Size() == retained && matches == queryIterations * expectedMatchesPerQuery ? 0 : 3;
}
