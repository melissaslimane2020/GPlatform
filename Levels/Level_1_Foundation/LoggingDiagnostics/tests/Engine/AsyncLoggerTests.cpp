#include "GPlatform/Core/Logger.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <utility>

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



    class FailingSink final : public GPlatform::Core::ILogSink
    {
    public:
        bool Write(const GPlatform::Core::LogRecord&) override
        {
            throw std::runtime_error("intentional sink failure");
        }
        bool Flush() override
        {
            throw std::runtime_error("intentional sink flush failure");
        }
    };

    class CapturingSink final : public GPlatform::Core::ILogSink
    {
    public:
        bool Write(const GPlatform::Core::LogRecord& record) noexcept override
        {
            try
            {
                std::lock_guard lock(mutex);
                messages.push_back(record.message);
                lastRecord = record;
                ++writes;
                return true;
            }
            catch (...) { return false; }
        }
        bool Flush() noexcept override
        {
            ++flushes;
            return true;
        }
        std::mutex mutex;
        std::vector<std::wstring> messages;
        GPlatform::Core::LogRecord lastRecord;
        std::atomic<std::size_t> writes{ 0 };
        std::atomic<std::size_t> flushes{ 0 };
    };

    void TestMultipleOutputSinks()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger failed to initialize for output sink test.");
        auto sink = std::make_shared<CapturingSink>();
        const auto sinkId = Logger::AddSink(sink);
        Require(sinkId != 0, "Logger rejected a valid custom output sink.");
        Require(Logger::SinkCount() >= 1, "Registered output sink was not retained.");
        const auto failingSinkId = Logger::AddSink(std::make_shared<FailingSink>());
        Require(failingSinkId != 0, "Logger rejected the failure-isolation test sink.");

        const auto callerThreadId = static_cast<std::uint64_t>(GetCurrentThreadId());
        const auto logPath = Logger::LogPath();
        Logger::Write(LogLevel::Warning, L"custom-sink-record-سلام", L"Tests", L"OutputSinks", L"Rendering");
        Require(!Logger::Flush(), "Logger did not report a failing custom sink Flush.");
        Require(sink->writes.load() == 1, "A failing sink prevented delivery to another output sink.");
        Require(sink->writes.load() == 1, "Custom sink did not receive exactly one asynchronous record.");
        Require(sink->flushes.load() > 0, "Custom sink Flush was not invoked.");
        {
            std::lock_guard lock(sink->mutex);
            Require(sink->messages.size() == 1 && sink->messages.front() == L"custom-sink-record-سلام",
                "Custom sink received a corrupted or unexpected log record.");
            Require(sink->lastRecord.timestamp.time_since_epoch().count() > 0,
                "Logger did not capture an event timestamp at the call site.");
            Require(sink->lastRecord.threadId == callerThreadId,
                "Logger recorded the writer thread instead of the producer thread ID.");
            Require(sink->lastRecord.subsystem == L"Rendering",
                "Logger did not preserve the explicit subsystem context.");
            Require(sink->lastRecord.formattedMessage.find(L"[thread=") != std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(L"[subsystem=Rendering]") != std::wstring::npos,
                "Formatted log output omitted contextual metadata.");
        }

        std::ifstream persistedLog(logPath, std::ios::binary);
        Require(persistedLog.is_open(), "Contextual log file could not be reopened.");
        bool persistedContext = false;
        std::string persistedLine;
        while (std::getline(persistedLog, persistedLine))
        {
            if (persistedLine.find("custom-sink-record-") == std::string::npos) continue;
            Require(persistedLine.find("[thread=") != std::string::npos &&
                persistedLine.find("[subsystem=Rendering]") != std::string::npos,
                "Persisted file output omitted contextual metadata.");
            persistedContext = true;
        }
        Require(persistedContext, "Contextual log record was not persisted to the file sink.");

        Require(Logger::RemoveSink(failingSinkId), "Logger failed to remove the failing output sink.");
        Require(Logger::Flush(), "Logger did not recover after removing the failing sink.");
        Require(Logger::RemoveSink(sinkId), "Logger failed to remove a registered output sink.");
        Require(!Logger::RemoveSink(sinkId), "Logger removed the same output sink more than once.");
        Logger::Write(LogLevel::Warning, L"must-not-reach-removed-sink", L"Tests", L"OutputSinks");
        Require(Logger::Flush(), "Logger failed to flush after removing a custom sink.");
        Require(sink->writes.load() == 1, "Removed sink continued receiving records.");
        Logger::Shutdown();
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

    void TestRuntimeFiltering()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger failed to initialize for filtering test.");

        LogFilter filter;
        filter.minimumLevel = LogLevel::Warning;
        filter.maximumLevel = LogLevel::Fatal;
        filter.includedSources = { L"Rendering", L"Physics" };
        filter.excludedSources = { L"Physics" };
        filter.includedCategories = { L"Performance", L"Lifecycle" };
        Require(Logger::SetFilter(std::move(filter)), "Logger rejected a valid filtering configuration.");

        Logger::Write(LogLevel::Info, L"must-filter-level", L"Rendering", L"Performance");
        Logger::Write(LogLevel::Warning, L"must-keep-render-performance", L"Rendering", L"Performance");
        Logger::Write(LogLevel::Error, L"must-filter-source", L"Audio", L"Performance");
        Logger::Write(LogLevel::Fatal, L"must-keep-render-lifecycle", L"Rendering", L"Lifecycle");
        Logger::Write(LogLevel::Warning, L"must-filter-excluded-source", L"Physics", L"Performance");
        Logger::Write(LogLevel::Warning, L"must-filter-category", L"Rendering", L"Networking");

        Require(Logger::Flush(), "Filtered logger did not flush accepted records.");
        const auto stats = Logger::Statistics();
        Require(stats.accepted == 2 && stats.written == 2,
            "Filtering did not preserve exactly the two records matching every dimension.");
        Require(stats.filtered == 4,
            "Filtering statistics did not count all rejected records.");
        const auto active = Logger::GetFilter();
        Require(active.minimumLevel == LogLevel::Warning &&
            active.includedSources.size() == 2 && active.includedCategories.size() == 2,
            "Runtime filter snapshot did not preserve the applied rules.");

        Logger::ResetFilter();
        Logger::Write(LogLevel::Info, L"filter-reset-allows-record", L"Audio", L"Networking");
        Require(Logger::Flush(), "Logger failed to flush after filter reset.");
        Require(Logger::Statistics().written == 3,
            "ResetFilter did not restore the pass-through behavior.");
        Logger::Shutdown();
    }

    void TestRuntimeConfiguration()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger failed to initialize for runtime configuration test.");
        auto sink = std::make_shared<CapturingSink>();
        const auto sinkId = Logger::AddSink(sink);
        Require(sinkId != 0, "Runtime configuration test could not register its capture sink.");

        const auto before = Logger::GetRuntimeConfig();
        RuntimeLogConfig config;
        config.filter.minimumLevel = LogLevel::Warning;
        config.filter.includedSubsystems = { L"Rendering" };
        config.rotationPolicy.maximumFileBytes = 4096;
        config.rotationPolicy.maximumArchives = 3;
        config.rotationPolicy.rotateDaily = false;
        Require(Logger::SetRuntimeConfig(config),
            "Logger rejected a valid complete runtime configuration.");
        const auto applied = Logger::GetRuntimeConfig();
        Require(applied.generation > before.generation,
            "Runtime configuration generation did not advance.");
        Require(applied.filter.minimumLevel == LogLevel::Warning &&
            applied.filter.includedSubsystems.size() == 1 &&
            applied.rotationPolicy.maximumFileBytes == 4096 &&
            !applied.rotationPolicy.rotateDaily,
            "Runtime configuration snapshot did not preserve all applied settings.");

        Logger::Write(LogLevel::Info, L"runtime-config-filtered-level", L"Editor", L"Diagnostics", L"Rendering");
        Logger::Write(LogLevel::Warning, L"runtime-config-filtered-subsystem", L"Audio", L"Diagnostics", L"Audio");
        Logger::Write(LogLevel::Warning, L"runtime-config-accepted", L"Renderer", L"Diagnostics", L"Rendering");
        Require(Logger::Flush(), "Logger failed to flush the first live configuration.");
        Require(sink->writes.load() == 1,
            "Live level and subsystem filters did not affect newly submitted records.");
        Require(Logger::Statistics().running,
            "Applying runtime configuration stopped the logger.");

        config = Logger::GetRuntimeConfig();
        config.filter.minimumLevel = LogLevel::Error;
        config.filter.includedSubsystems.clear();
        config.filter.excludedSubsystems = { L"Audio" };
        config.rotationPolicy.maximumFileBytes = 0;
        config.enabled = false;
        Require(Logger::SetRuntimeConfig(config),
            "Logger rejected a valid second runtime configuration.");
        const auto disabled = Logger::GetRuntimeConfig();
        Require(disabled.generation > applied.generation && !disabled.enabled &&
            disabled.filter.minimumLevel == LogLevel::Error &&
            disabled.rotationPolicy.maximumFileBytes == 0,
            "Second runtime configuration was not published atomically.");

        Logger::Write(LogLevel::Fatal, L"runtime-config-disabled", L"Renderer", L"Diagnostics", L"Rendering");
        Require(Logger::Flush(), "Logger failed to flush after runtime logging was disabled.");
        Require(sink->writes.load() == 1,
            "Disabling logging did not immediately suppress subsequent records.");

        config = Logger::GetRuntimeConfig();
        config.enabled = true;
        Require(Logger::SetRuntimeConfig(config),
            "Logger could not re-enable logging while the engine remained active.");
        Logger::Write(LogLevel::Warning, L"runtime-config-filtered-new-level", L"Renderer", L"Diagnostics", L"Rendering");
        Logger::Write(LogLevel::Error, L"runtime-config-accepted-after-enable", L"Renderer", L"Diagnostics", L"Rendering");
        Logger::Write(LogLevel::Error, L"runtime-config-excluded-subsystem", L"Audio", L"Diagnostics", L"Audio");
        Require(Logger::Flush(), "Logger failed to flush after live reconfiguration.");
        Require(sink->writes.load() == 2,
            "Re-enabling or changing subsystem filters did not affect live log traffic.");

        const auto stable = Logger::GetRuntimeConfig();
        auto invalid = stable;
        invalid.filter.minimumLevel = LogLevel::Fatal;
        invalid.filter.maximumLevel = LogLevel::Info;
        Require(!Logger::SetRuntimeConfig(invalid),
            "Logger accepted an invalid runtime configuration.");
        const auto afterRejected = Logger::GetRuntimeConfig();
        Require(afterRejected.generation == stable.generation &&
            afterRejected.filter.minimumLevel == stable.filter.minimumLevel &&
            afterRejected.enabled == stable.enabled,
            "Rejected runtime configuration partially changed the active snapshot.");

        Require(Logger::RemoveSink(sinkId),
            "Runtime configuration test could not remove its capture sink.");
        Logger::ResetRuntimeConfig();
        Require(Logger::GetRuntimeConfig().enabled,
            "ResetRuntimeConfig did not restore the default enabled state.");
        Logger::Shutdown();
    }

    void TestSizeBasedRotation()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger failed to initialize for rotation test.");
        LogRotationPolicy policy;
        policy.maximumFileBytes = 220;
        policy.maximumArchives = 2;
        policy.rotateDaily = false;
        Require(Logger::SetRotationPolicy(policy), "Logger rejected the size rotation policy.");
        const auto configured = Logger::GetRotationPolicy();
        Require(configured.maximumFileBytes == policy.maximumFileBytes &&
            configured.maximumArchives == policy.maximumArchives && !configured.rotateDaily,
            "Logger did not return the active rotation policy.");
        const auto activePath = Logger::LogPath();

        for (int index = 0; index < 12; ++index)
            Logger::Write(LogLevel::Warning,
                L"rotation-record-" + std::to_wstring(index) + L"-" + std::wstring(72, L'x'));

        Require(Logger::Flush(), "Logger did not flush after size-based rotation.");
        Logger::Shutdown();

        std::size_t archiveCount = 0;
        std::size_t matchingRecords = 0;
        std::error_code error;
        for (std::filesystem::directory_iterator it(activePath.parent_path(), error), end;
            !error && it != end; it.increment(error))
        {
            if (!it->is_regular_file(error) || error) { error.clear(); continue; }
            const auto name = it->path().filename().wstring();
            if (name.rfind(L"editor.", 0) == 0 && it->path().extension() == L".log")
                ++archiveCount;
            std::ifstream input(it->path(), std::ios::binary);
            std::string line;
            while (std::getline(input, line))
                if (line.find("rotation-record-") != std::string::npos) ++matchingRecords;
        }
        Require(!error, "Could not enumerate rotated log files.");
        Require(archiveCount > 0, "Size-based rotation did not create an archive.");
        Require(archiveCount <= policy.maximumArchives, "Log rotation did not enforce archive retention.");
        Require(matchingRecords == 12, "Rotation lost or duplicated accepted log records.");

        Require(Logger::SetRotationPolicy(LogRotationPolicy{}), "Logger could not restore default rotation policy.");
    }

    void TestLogRetentionManagement(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto appData = root / L"retention";
        Require(_wputenv_s(L"LOCALAPPDATA", appData.c_str()) == 0,
            "Could not isolate the retention test log directory.");
        const auto logDirectory = appData / L"GPlatform" / L"Logs";
        std::error_code error;
        std::filesystem::create_directories(logDirectory, error);
        Require(!error, "Could not create the retention test archive directory.");
        const auto expired = logDirectory / L"editor.20000101-000000.log";
        const auto protectedArchive = logDirectory / L"editor.20000102-000000.log";
        const auto recent = logDirectory / L"editor.20990101-000000.log";
        const auto unrelated = logDirectory / L"unrelated.log";
        for (const auto& path : { expired, protectedArchive, recent, unrelated })
        {
            std::ofstream output(path, std::ios::binary);
            output << "retention-test-data";
            Require(output.good(), "Could not create a retention fixture archive.");
        }
        const auto oldTime = std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 * 365);
        std::filesystem::last_write_time(expired, oldTime, error);
        Require(!error, "Could not age the expired archive fixture.");
        std::filesystem::last_write_time(protectedArchive, oldTime, error);
        Require(!error, "Could not age the protected archive fixture.");
        LogRetentionPolicy policy;
        policy.enabled = true;
        policy.maximumAge = std::chrono::hours(24 * 30);
        policy.protectedFileNames = { protectedArchive.filename().wstring() };
        Require(Logger::SetRetentionPolicy(policy), "Logger rejected a valid retention policy.");
        Require(Logger::Initialize(), "Logger failed to initialize for retention tests.");
        Require(Logger::RunRetentionCleanupNow(), "Retention cleanup reported a filesystem failure.");
        Require(!std::filesystem::exists(expired), "Expired archived log was not deleted.");
        Require(std::filesystem::exists(protectedArchive), "Protected archived log was deleted.");
        Require(std::filesystem::exists(recent), "Recent archived log was deleted.");
        Require(std::filesystem::exists(unrelated), "Retention cleanup touched an unrelated file.");
        const auto stats = Logger::Statistics();
        Require(stats.retentionDeletedFiles >= 1 && stats.retentionDeletedBytes > 0,
            "Retention cleanup did not report the actual deletion and reclaimed bytes.");
        Require(stats.retentionProtectedFiles >= 1,
            "Retention cleanup did not report the protected archive.");
        Logger::Shutdown();
        Require(Logger::SetRetentionPolicy(LogRetentionPolicy{}),
            "Logger could not restore the default retention policy.");
    }


    void TestSensitiveDataRedaction()
    {
        using namespace GPlatform::Core;
        Require(Logger::Initialize(), "Logger failed to initialize for sensitive-data redaction test.");
        auto sink = std::make_shared<CapturingSink>();
        const auto sinkId = Logger::AddSink(sink);
        Require(sinkId != 0, "Could not register the sensitive-data capture sink.");

        const std::wstring secretPassword = L"correct-horse-battery";
        const std::wstring secretApiKey = L"gpl-api-key-should-never-appear";
        const std::wstring secretBearer = L"bearer-token-should-never-appear";
        const std::wstring secretAccess = L"access-token-should-never-appear";
        const std::wstring secretClient = L"client-secret-should-never-appear";
        const std::wstring secretRefresh = L"refresh-token-should-never-appear";
        const auto payload = L"login password=" + secretPassword +
            L"; api_key=" + secretApiKey +
            L"; clientSecret=" + secretClient +
            L"; Authorization: Bearer " + secretBearer +
            L"\nrequest access_token=" + secretAccess +
            L" refreshToken=" + secretRefresh;
        Logger::Write(LogLevel::Error, payload, L"SecurityTests", L"CredentialLeak", L"Networking");
        Require(Logger::Flush(), "Sensitive-data redaction logger did not flush.");

        {
            std::lock_guard lock(sink->mutex);
            Require(sink->messages.size() == 1, "Sensitive-data test record did not reach its sink.");
            const auto& safe = sink->messages.front();
            Require(safe.find(secretPassword) == std::wstring::npos &&
                safe.find(secretApiKey) == std::wstring::npos &&
                safe.find(secretBearer) == std::wstring::npos &&
                safe.find(secretAccess) == std::wstring::npos &&
                safe.find(secretClient) == std::wstring::npos &&
                safe.find(secretRefresh) == std::wstring::npos,
                "A credential reached a custom output sink without redaction.");
            Require(safe.find(L"[REDACTED]") != std::wstring::npos,
                "Redaction marker was not inserted into the sink payload.");
            Require(sink->lastRecord.formattedMessage.find(secretPassword) == std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(secretApiKey) == std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(secretBearer) == std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(secretAccess) == std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(secretClient) == std::wstring::npos &&
                sink->lastRecord.formattedMessage.find(secretRefresh) == std::wstring::npos,
                "Formatted output exposed sensitive values.");
        }
        const auto stats = Logger::Statistics();
        Require(stats.redactedValues >= 6, "Logger did not count redacted sensitive values.");

        std::ifstream persisted(Logger::LogPath(), std::ios::binary);
        Require(persisted.is_open(), "Could not reopen the persisted security test log.");
        std::string line;
        bool found = false;
        while (std::getline(persisted, line))
        {
            if (line.find("CredentialLeak") == std::string::npos) continue;
            found = true;
            Require(line.find("correct-horse-battery") == std::string::npos &&
                line.find("gpl-api-key-should-never-appear") == std::string::npos &&
                line.find("bearer-token-should-never-appear") == std::string::npos &&
                line.find("access-token-should-never-appear") == std::string::npos &&
                line.find("client-secret-should-never-appear") == std::string::npos &&
                line.find("refresh-token-should-never-appear") == std::string::npos,
                "A credential was persisted to the log file.");
        }
        Require(found, "Sanitized security test record was not persisted.");
        Require(Logger::RemoveSink(sinkId), "Could not remove the security capture sink.");
        Logger::Shutdown();
    }


    void TestStorageFailureAndRecovery(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto blockedPath = root / L"logger-storage-blocker";
        {
            std::ofstream blocker(blockedPath, std::ios::binary);
            Require(blocker.good(), "Could not create the storage-failure fixture.");
            blocker << "not a directory";
        }
        Require(_wputenv_s(L"LOCALAPPDATA", blockedPath.c_str()) == 0,
            "Could not configure the intentionally invalid storage location.");
        Require(!Logger::Initialize(),
            "Logger initialized despite LOCALAPPDATA resolving to a regular file.");
        Require(!Logger::Statistics().running,
            "Logger reported running after storage initialization failed.");

        const auto recoveryRoot = root / L"storage-recovery";
        std::error_code error;
        std::filesystem::create_directories(recoveryRoot, error);
        Require(!error, "Could not create the logger storage recovery directory.");
        Require(_wputenv_s(L"LOCALAPPDATA", recoveryRoot.c_str()) == 0,
            "Could not restore a valid LOCALAPPDATA location.");
        Require(Logger::Initialize(),
            "Logger did not recover after the storage location became writable.");
        Logger::Write(LogLevel::Warning, L"storage-recovery-record");
        Require(Logger::Flush(),
            "Logger did not persist a record after storage recovery.");
        const auto path = Logger::LogPath();
        Require(std::filesystem::exists(path),
            "Logger recovery did not create the active log file.");
        Logger::Shutdown();
        std::ifstream input(path, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(input)),
            std::istreambuf_iterator<char>());
        Require(bytes.find("storage-recovery-record") != std::string::npos,
            "Logger did not persist data after recovering from a storage failure.");
    }

    void TestHighVolumeConcurrentLogging(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto appData = root / L"high-volume";
        std::error_code error;
        std::filesystem::create_directories(appData, error);
        Require(!error, "Could not create the high-volume logger test directory.");
        Require(_wputenv_s(L"LOCALAPPDATA", appData.c_str()) == 0,
            "Could not isolate the high-volume logger test.");
        Logger::ResetRuntimeConfig();
        Require(Logger::Initialize(), "Logger failed to initialize for high-volume stress.");
        auto sink = std::make_shared<CapturingSink>();
        const auto sinkId = Logger::AddSink(sink);
        Require(sinkId != 0, "Could not register the high-volume capture sink.");

        constexpr std::size_t producerCount = 12;
        constexpr std::size_t recordsPerProducer = 1600;
        std::atomic<bool> start{ false };
        std::vector<std::thread> producers;
        producers.reserve(producerCount);
        for (std::size_t producer = 0; producer < producerCount; ++producer)
        {
            producers.emplace_back([producer, &start]
            {
                while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
                for (std::size_t index = 0; index < recordsPerProducer; ++index)
                    Logger::Write(LogLevel::Warning,
                        L"stress-" + std::to_wstring(producer) + L"-" + std::to_wstring(index),
                        L"IntegrationTest", L"Stress", L"Logger");
            });
        }

        std::thread reconfigurer([&start]
        {
            while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
            for (std::size_t index = 0; index < 80; ++index)
            {
                auto config = Logger::GetRuntimeConfig();
                config.filter.minimumLevel = LogLevel::Warning;
                config.filter.maximumLevel = LogLevel::Fatal;
                config.rotationPolicy.maximumFileBytes = (index % 2 == 0) ? 0 : 8u * 1024u * 1024u;
                Require(Logger::SetRuntimeConfig(std::move(config)),
                    "Concurrent runtime reconfiguration failed during logging stress.");
            }
        });

        start.store(true, std::memory_order_release);
        for (auto& producer : producers) producer.join();
        reconfigurer.join();
        Require(Logger::Flush(), "High-volume logger stress did not flush successfully.");
        const auto stats = Logger::Statistics();
        constexpr std::size_t expected = producerCount * recordsPerProducer;
        Require(stats.accepted == expected && stats.written == expected,
            "High-volume stress lost or failed to persist accepted log records.");
        Require(stats.dropped == 0 && stats.queued == 0,
            "High-volume blocking-severity logging unexpectedly dropped or retained records.");
        Require(sink->writes.load() == expected,
            "The concurrent output sink missed or duplicated high-volume records.");
        Require(Logger::RemoveSink(sinkId),
            "Could not remove the high-volume capture sink.");
        Logger::Shutdown();
    }

    void TestShutdownDuringConcurrentWrites(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto appData = root / L"shutdown-race";
        std::error_code error;
        std::filesystem::create_directories(appData, error);
        Require(!error, "Could not create the shutdown-race logger directory.");
        Require(_wputenv_s(L"LOCALAPPDATA", appData.c_str()) == 0,
            "Could not isolate the shutdown-race logger test.");
        Logger::ResetRuntimeConfig();
        Require(Logger::Initialize(), "Logger failed to initialize for shutdown-race test.");

        constexpr std::size_t producerCount = 6;
        constexpr std::size_t recordsPerProducer = 2500;
        std::atomic<bool> start{ false };
        std::atomic<std::size_t> ready{ 0 };
        std::vector<std::thread> producers;
        producers.reserve(producerCount);
        for (std::size_t producer = 0; producer < producerCount; ++producer)
        {
            producers.emplace_back([producer, &start, &ready]
            {
                ready.fetch_add(1, std::memory_order_release);
                while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
                for (std::size_t index = 0; index < recordsPerProducer; ++index)
                    Logger::Write(LogLevel::Warning,
                        L"shutdown-race-" + std::to_wstring(producer) + L"-" + std::to_wstring(index));
            });
        }
        while (ready.load(std::memory_order_acquire) != producerCount) std::this_thread::yield();
        start.store(true, std::memory_order_release);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        Logger::Shutdown();
        for (auto& producer : producers) producer.join();

        const auto stopped = Logger::Statistics();
        Require(!stopped.running && stopped.queued == 0,
            "Logger did not reach a fully stopped and drained lifecycle state.");
        Require(stopped.written == stopped.accepted,
            "Shutdown returned before all accepted records were persisted.");

        Require(Logger::Initialize(),
            "Logger could not initialize after shutdown raced with producer threads.");
        Logger::Write(LogLevel::Error, L"post-shutdown-reinitialization");
        Require(Logger::Flush(),
            "Logger failed to flush after concurrent shutdown and reinitialization.");
        Require(Logger::Statistics().written == 1,
            "Reinitialized logger did not start with a clean session counter.");
        Logger::Shutdown();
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
        TestRuntimeFiltering();
        TestRuntimeConfiguration();
        TestSizeBasedRotation();
        TestLogRetentionManagement(root);
        TestRestart();
        TestMultipleOutputSinks();
        TestSensitiveDataRedaction();
        TestStorageFailureAndRecovery(root);
        TestHighVolumeConcurrentLogging(root);
        TestShutdownDuringConcurrentWrites(root);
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
