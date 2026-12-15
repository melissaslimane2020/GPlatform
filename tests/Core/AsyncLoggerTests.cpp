#include "GPlatform/Core/Logger.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            OutputDebugStringA(message);
            OutputDebugStringA("\n");
            std::abort();
        }
    }

    void TestConcurrentEnqueueAndDrain(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        Require(_wputenv_s(L"LOCALAPPDATA", root.c_str()) == 0,
            "Could not redirect LOCALAPPDATA to the isolated logger test directory.");
        Require(Logger::Initialize(), "Asynchronous logger failed to initialize.");
        Require(Logger::Initialize(), "Logger initialization was not idempotent.");

        constexpr std::size_t threadCount = 8;
        constexpr std::size_t recordsPerThread = 750;
        std::vector<std::thread> producers;
        producers.reserve(threadCount);
        for (std::size_t threadIndex = 0; threadIndex < threadCount; ++threadIndex)
        {
            producers.emplace_back([threadIndex]
            {
                for (std::size_t record = 0; record < recordsPerThread; ++record)
                {
                    const auto message = L"async-test-" + std::to_wstring(threadIndex) +
                        L"-" + std::to_wstring(record);
                    Logger::Write(LogLevel::Info, message);
                }
            });
        }
        for (auto& producer : producers) producer.join();
        Logger::Write(LogLevel::Warning, L"async-test-warning-سلام");
        Logger::Write(LogLevel::Error, L"async-test-error-ошибка");

        Require(Logger::Flush(), "Logger Flush did not drain and persist the accepted records.");
        const auto stats = Logger::Statistics();
        Require(stats.running, "Logger stopped before explicit shutdown.");
        Require(stats.queued == 0, "Logger retained queued records after Flush.");
        Require(stats.accepted == threadCount * recordsPerThread + 2,
            "Logger did not accept every record in the non-overloaded concurrency test.");
        Require(stats.written == stats.accepted,
            "Logger Flush returned before every accepted record was persisted.");
        Require(stats.dropped == 0,
            "Logger unexpectedly dropped records below the configured queue capacity.");
        Require(stats.capacity >= 1024, "Logger queue capacity is unexpectedly small.");

        const auto path = Logger::LogPath();
        Require(std::filesystem::exists(path), "Logger did not create its persistent log file.");
        Logger::Shutdown();
        Require(!Logger::Statistics().running, "Logger remained running after Shutdown.");
        Logger::Shutdown();

        std::ifstream input(path, std::ios::binary);
        Require(input.is_open(), "Persisted log file could not be reopened.");
        std::size_t lineCount = 0;
        std::string line;
        while (std::getline(input, line))
        {
            if (line.find("async-test-") != std::string::npos)
                ++lineCount;
        }
        Require(lineCount == threadCount * recordsPerThread + 2,
            "Persisted log file is missing or duplicating concurrent records.");
    }

    void TestRestart()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger could not restart after a clean shutdown.");
        Logger::Write(LogLevel::Warning, L"logger-restart-verification");
        Require(Logger::Flush(), "Restarted logger failed to flush.");
        Require(Logger::Statistics().written == 1,
            "Restarted logger counters were not reset for the new session.");
        Logger::Shutdown();
    }
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() / L"GPlatformAsyncLoggerTests";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    Require(!error, "Could not create the isolated logger test directory.");

    try
    {
        TestConcurrentEnqueueAndDrain(root);
        TestRestart();
        std::filesystem::remove_all(root, error);
        return 0;
    }
    catch (...)
    {
        GPlatform::Core::Logger::Shutdown();
        std::filesystem::remove_all(root, error);
        throw;
    }
}
