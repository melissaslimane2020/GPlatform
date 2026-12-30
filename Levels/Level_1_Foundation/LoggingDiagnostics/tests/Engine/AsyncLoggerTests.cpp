#include "GPlatform/Diagnostics/Logging/Logger.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace GPlatform::Diagnostics;

    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            std::fprintf(stderr, "%s\n", message);
            std::abort();
        }
    }

    class RejectingSink final : public ILogSink
    {
    public:
        DiagnosticResult<void> Write(const LogRecord&) override
        {
            return { DiagnosticError::IoFailure, "intentional test sink failure" };
        }

        DiagnosticResult<void> Flush() override
        {
            return {};
        }
    };

    void TestConcurrentDeliveryAndFlush()
    {
        constexpr std::size_t threadCount = 6;
        constexpr std::size_t recordsPerThread = 200;

        auto sink = std::make_shared<MemorySink>(threadCount * recordsPerThread);
        Logger logger;
        Require(static_cast<bool>(logger.AddSink(sink)), "Could not register memory sink.");
        Require(static_cast<bool>(logger.Start()), "Logger did not start.");
        Require(static_cast<bool>(logger.Start()), "Logger Start should be idempotent.");

        std::atomic<std::size_t> accepted{ 0 };
        std::vector<std::thread> producers;
        producers.reserve(threadCount);
        for (std::size_t threadIndex = 0; threadIndex < threadCount; ++threadIndex)
        {
            producers.emplace_back([&, threadIndex]
            {
                for (std::size_t recordIndex = 0; recordIndex < recordsPerThread; ++recordIndex)
                {
                    const auto message = "producer-" + std::to_string(threadIndex) +
                        "-record-" + std::to_string(recordIndex);
                    if (logger.Log(DiagnosticSeverity::Info, "concurrency", message))
                        accepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& producer : producers)
            producer.join();

        Require(static_cast<bool>(logger.Flush()), "Logger Flush failed.");
        const auto statistics = logger.Statistics();
        const auto records = sink->Snapshot();
        Require(accepted.load() == threadCount * recordsPerThread,
            "Logger rejected records below the configured queue capacity.");
        Require(statistics.accepted == accepted.load(), "Accepted-record statistics mismatch.");
        Require(statistics.written == accepted.load(), "Not every accepted record was written.");
        Require(statistics.dropped == 0, "Logger dropped records below queue capacity.");
        Require(statistics.queued == 0, "Queue was not empty after Flush.");
        Require(records.size() == accepted.load(), "Memory sink lost or duplicated records.");
        Require(static_cast<bool>(logger.Stop()), "Logger did not stop.");
        Require(static_cast<bool>(logger.Stop()), "Logger Stop should be idempotent.");
    }

    void TestFilteringAndSecretRedaction()
    {
        auto sink = std::make_shared<MemorySink>();
        Logger logger;
        Require(static_cast<bool>(logger.AddSink(sink)), "Could not register filtering sink.");

        LogFilter filter;
        filter.minimum = DiagnosticSeverity::Warning;
        filter.categories.insert("security");
        logger.SetFilter(filter);
        Require(static_cast<bool>(logger.Start()), "Logger did not start for filtering test.");

        Require(!logger.Log(DiagnosticSeverity::Info, "security", "below-threshold"),
            "Below-threshold record was accepted.");
        Require(!logger.Log(DiagnosticSeverity::Error, "renderer", "wrong-category"),
            "Record outside the category filter was accepted.");

        LogRecord record;
        record.severity = DiagnosticSeverity::Error;
        record.category = "security";
        record.message = "password=hunter2 token=abc123 safe";
        record.fields.push_back({ "api_key", std::string("private-value") });
        Require(logger.Log(std::move(record)), "Valid filtered record was rejected.");
        Require(static_cast<bool>(logger.Flush()), "Filtering logger Flush failed.");

        const auto statistics = logger.Statistics();
        const auto records = sink->Snapshot();
        Require(statistics.filtered == 2, "Filtered-record statistics mismatch.");
        Require(records.size() == 1, "Filtering did not retain exactly one record.");
        Require(records.front().message.find("hunter2") == std::string::npos,
            "Password value was not redacted.");
        Require(records.front().message.find("abc123") == std::string::npos,
            "Token value was not redacted.");
        Require(std::get<std::string>(records.front().fields.front().value) == "[REDACTED]",
            "Sensitive structured field was not redacted.");
        Require(static_cast<bool>(logger.Stop()), "Filtering logger did not stop.");
    }

    void TestSinkFailureIsReported()
    {
        auto failingSink = std::make_shared<RejectingSink>();
        Logger logger;
        Require(static_cast<bool>(logger.AddSink(failingSink)), "Could not register failing sink.");
        Require(static_cast<bool>(logger.Start()), "Logger did not start for failure test.");
        Require(logger.Log(DiagnosticSeverity::Error, "failure", "sink-error"),
            "Logger rejected the failure-injection record.");
        Require(static_cast<bool>(logger.Flush()), "Sink Flush unexpectedly failed.");
        const auto statistics = logger.Statistics();
        Require(statistics.accepted == 1, "Failure test did not accept its record.");
        Require(statistics.writeErrors == 1, "Sink write failure was not counted.");
        Require(statistics.written == 0, "Failed sink write was counted as successful.");
        Require(static_cast<bool>(logger.Stop()), "Logger did not stop after sink failure.");
    }
}

int main()
{
    TestConcurrentDeliveryAndFlush();
    TestFilteringAndSecretRedaction();
    TestSinkFailureIsReported();
    return 0;
}
