#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <latch>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t TraceCapacity = 8192;

struct Summary {
    std::size_t samples{};
    double p50Ns{};
    double p95Ns{};
    double p99Ns{};
    double maxNs{};
    double operationsPerSecond{};
    std::uint64_t droppedSpans{};
};

double Quantile(const std::vector<double>& sorted, double percentile) {
    if (sorted.empty()) return 0.0;
    const auto rank = static_cast<std::size_t>(
        std::ceil(percentile * static_cast<double>(sorted.size())));
    const auto index = (std::max)(std::size_t{1}, rank) - 1;
    return sorted[(std::min)(index, sorted.size() - 1)];
}

Summary RunScenario(std::size_t iterations, std::size_t threadCount, bool tracing) {
    GPlatform::Diagnostics::Tracer tracer(TraceCapacity);
    std::atomic<bool> failed{false};
    std::atomic<std::uint64_t> sink{0};
    std::vector<std::vector<double>> perThread(threadCount);
    for (auto& samples : perThread) samples.reserve(iterations);

    std::latch ready(static_cast<std::ptrdiff_t>(threadCount));
    std::latch start(1);
    std::vector<std::thread> workers;
    workers.reserve(threadCount);

    for (std::size_t worker = 0; worker < threadCount; ++worker) {
        workers.emplace_back([&, worker] {
            auto& samples = perThread[worker];
            std::uint64_t localWork = static_cast<std::uint64_t>(worker + 1);
            ready.count_down();
            start.wait();

            for (std::size_t i = 0; i < iterations; ++i) {
                const auto begin = Clock::now();
                std::shared_ptr<GPlatform::Diagnostics::Span> span;
                if (tracing) span = tracer.StartSpan("benchmark.operation");

                std::uint64_t value = static_cast<std::uint64_t>(i + 1) ^ localWork;
                for (unsigned step = 0; step < 12; ++step) {
                    value = (value * 0x9E3779B185EBCA87ull) ^ (value >> 17) ^ step;
                }
                localWork ^= value;

                if (span && !tracer.EndSpan(span)) {
                    failed.store(true, std::memory_order_relaxed);
                }
                const auto end = Clock::now();
                samples.push_back(std::chrono::duration<double, std::nano>(end - begin).count());
            }
            sink.fetch_xor(localWork, std::memory_order_relaxed);
        });
    }

    ready.wait();
    const auto wallStart = Clock::now();
    start.count_down();
    for (auto& worker : workers) worker.join();
    const auto wallEnd = Clock::now();

    if (failed.load(std::memory_order_relaxed)) {
        std::cerr << "Tracer failed to complete a benchmark span.\n";
        std::exit(2);
    }

    std::vector<double> allSamples;
    allSamples.reserve(iterations * threadCount);
    for (auto& samples : perThread) {
        allSamples.insert(allSamples.end(), samples.begin(), samples.end());
    }
    std::sort(allSamples.begin(), allSamples.end());

    const auto elapsedSeconds = std::chrono::duration<double>(wallEnd - wallStart).count();
    Summary result;
    result.samples = allSamples.size();
    result.p50Ns = Quantile(allSamples, 0.50);
    result.p95Ns = Quantile(allSamples, 0.95);
    result.p99Ns = Quantile(allSamples, 0.99);
    result.maxNs = allSamples.empty() ? 0.0 : allSamples.back();
    result.operationsPerSecond = elapsedSeconds > 0.0
        ? static_cast<double>(result.samples) / elapsedSeconds : 0.0;
    result.droppedSpans = tracer.DroppedSpans();
    const auto retainedSpans = tracer.Snapshot().size();
    const bool recorderAccountingValid = tracing
        ? retainedSpans <= TraceCapacity && retainedSpans + result.droppedSpans == result.samples
        : retainedSpans == 0 && result.droppedSpans == 0;

    if (!recorderAccountingValid || result.samples != iterations * threadCount ||
        !(result.p50Ns <= result.p95Ns && result.p95Ns <= result.p99Ns &&
          result.p99Ns <= result.maxNs) ||
        !std::isfinite(result.operationsPerSecond) || result.operationsPerSecond <= 0.0) {
        std::cerr << "Invalid benchmark result or incomplete sample set.\n";
        std::exit(3);
    }
    (void)sink;
    return result;
}

bool ParsePositive(std::string_view text, std::size_t& value) {
    std::size_t parsed{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || parsed == 0) {
        return false;
    }
    value = parsed;
    return true;
}

void PrintRow(std::string_view mode, std::size_t threads, const Summary& result,
    const Summary* baseline) {
    const auto overhead = [baseline](double measured, double reference) {
        return baseline && reference > 0.0 ? ((measured - reference) / reference) * 100.0 : 0.0;
    };
    const double throughputLoss = baseline && baseline->operationsPerSecond > 0.0
        ? ((baseline->operationsPerSecond - result.operationsPerSecond) /
            baseline->operationsPerSecond) * 100.0 : 0.0;

    std::cout << mode << ',' << threads << ',' << result.samples << ','
        << result.p50Ns << ',' << result.p95Ns << ',' << result.p99Ns << ','
        << result.maxNs << ',' << result.operationsPerSecond << ','
        << overhead(result.p50Ns, baseline ? baseline->p50Ns : 0.0) << ','
        << overhead(result.p95Ns, baseline ? baseline->p95Ns : 0.0) << ','
        << overhead(result.p99Ns, baseline ? baseline->p99Ns : 0.0) << ','
        << throughputLoss << ',' << result.droppedSpans << '\n';
}

} // namespace

int main(int argc, char** argv) {
    std::size_t iterations = 20000;
    std::size_t maximumThreads = (std::max)(std::size_t{1},
        (std::min)(std::size_t{4}, static_cast<std::size_t>(
            (std::max)(1u, std::thread::hardware_concurrency()))));

    for (int i = 1; i < argc; ++i) {
        if (i + 1 >= argc) {
            std::cerr << "Expected a value after " << argv[i] << '\n';
            return 1;
        }
        const std::string_view option(argv[i]);
        std::size_t value{};
        if (!ParsePositive(argv[++i], value)) {
            std::cerr << "Invalid positive integer for " << option << '\n';
            return 1;
        }
        if (option == "--iterations" && value >= 1000 && value <= 1000000) {
            iterations = value;
        } else if (option == "--max-threads" && value <= 64) {
            maximumThreads = value;
        } else {
            std::cerr << "Unsupported option or out-of-range value: " << option << '\n';
            return 1;
        }
    }

    if (iterations > 16000000 / maximumThreads) {
        std::cerr << "Requested total sample count exceeds the 16,000,000 sample safety limit.\\n";
        return 1;
    }

    // Warm both code paths before collecting samples; warm-up is never reported.
    (void)RunScenario(1000, 1, false);
    (void)RunScenario(1000, 1, true);

    std::vector<std::size_t> threadCounts;
    for (std::size_t count = 1; count <= maximumThreads; count *= 2) {
        threadCounts.push_back(count);
        if (count > maximumThreads / 2) break;
    }
    if (threadCounts.back() != maximumThreads) threadCounts.push_back(maximumThreads);

    std::cout << "mode,threads,samples,p50_ns,p95_ns,p99_ns,max_ns,ops_per_second,"
        << "p50_overhead_pct,p95_overhead_pct,p99_overhead_pct,throughput_loss_pct,dropped_spans\n";
    std::cout << std::setprecision(10);
    for (const auto threads : threadCounts) {
        const auto baseline = RunScenario(iterations, threads, false);
        const auto traced = RunScenario(iterations, threads, true);
        PrintRow("baseline", threads, baseline, nullptr);
        PrintRow("traced", threads, traced, &baseline);
    }
    return 0;
}
