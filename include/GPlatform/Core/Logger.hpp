#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <GPlatform/Core/TraceContext.hpp>
#include <vector>

namespace GPlatform::Core
{
    enum class LogLevel { Trace = 0, Debug = 1, Info = 2, Warning = 3, Error = 4, Fatal = 5 };

    struct LogRecord final
    {
        LogLevel level = LogLevel::Info;
        std::wstring message;
        std::wstring source;
        std::wstring category;
        std::wstring formattedMessage;
        std::chrono::system_clock::time_point timestamp{};
        std::uint64_t threadId = 0;
        std::wstring subsystem;
        std::string traceId;
        std::string spanId;
        std::string parentSpanId;
        std::string correlationId;
    };

    // Write runs on the logger writer thread. Flush runs from Logger::Flush or shutdown;
    // implementations must not call Logger::Flush/Shutdown recursively.
    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual bool Write(const LogRecord& record) = 0;
        virtual bool Flush() = 0;
    };

    using LogSinkId = std::uint64_t;

    // Writes Unicode records to the process console. When stdout is redirected,
    // UTF-8 bytes are written instead of attempting console-only APIs.
    class ConsoleLogSink final : public ILogSink
    {
    public:
        bool Write(const LogRecord& record) noexcept override;
        bool Flush() noexcept override;
    };

    struct LogFilter final
    {
        LogLevel minimumLevel = LogLevel::Info;
        LogLevel maximumLevel = LogLevel::Fatal;
        std::vector<std::wstring> includedSources;
        std::vector<std::wstring> excludedSources;
        std::vector<std::wstring> includedCategories;
        std::vector<std::wstring> excludedCategories;
        std::vector<std::wstring> includedSubsystems;
        std::vector<std::wstring> excludedSubsystems;
    };

    struct LogRotationPolicy final
    {
        std::uintmax_t maximumFileBytes = 10u * 1024u * 1024u;
        std::size_t maximumArchives = 5;
        bool rotateDaily = true;
    };

    struct LogRetentionPolicy final
    {
        bool enabled = true;
        std::chrono::hours maximumAge{ 24 * 30 };
        std::uintmax_t maximumTotalBytes = 0;
        std::vector<std::wstring> protectedFileNames;
    };

    // Immutable snapshots are atomically published to producer and writer threads.
    // A successful update affects new records without stopping or restarting the logger.
    struct RuntimeLogConfig final
    {
        LogFilter filter{};
        LogRotationPolicy rotationPolicy{};
        LogRetentionPolicy retentionPolicy{};
        bool enabled = true;
        std::uint64_t generation = 0;
    };

    struct LoggerStatistics final
    {
        std::uint64_t accepted = 0;
        std::uint64_t written = 0;
        std::uint64_t dropped = 0;
        std::uint64_t filtered = 0;
        std::size_t queued = 0;
        std::size_t capacity = 0;
        bool running = false;
        std::uint64_t retentionDeletedFiles = 0;
        std::uint64_t retentionDeletedBytes = 0;
        std::uint64_t retentionProtectedFiles = 0;
        std::uint64_t retentionErrors = 0;
        std::uint64_t lastRetentionSweepUnixSeconds = 0;
        std::uint64_t redactedValues = 0;
    };

    class Logger final
    {
    public:
        Logger() = delete;
        static bool Initialize();
        static void Shutdown() noexcept;
        static void Write(LogLevel level, std::wstring_view message) noexcept;
        // The legacy overload uses source as subsystem; the explicit overload preserves the supplied subsystem.
        static void Write(LogLevel level, std::wstring_view message,
            std::wstring_view source, std::wstring_view category) noexcept;
        static void Write(LogLevel level, std::wstring_view message,
            std::wstring_view source, std::wstring_view category,
            std::wstring_view subsystem) noexcept;
        static bool SetFilter(LogFilter filter) noexcept;
        static void ResetFilter() noexcept;
        static bool SetRotationPolicy(LogRotationPolicy policy) noexcept;
        static LogRotationPolicy GetRotationPolicy() noexcept;
        static bool SetRetentionPolicy(LogRetentionPolicy policy) noexcept;
        static LogRetentionPolicy GetRetentionPolicy() noexcept;
        static bool RunRetentionCleanupNow() noexcept;
        static LogFilter GetFilter();
        // Atomically replaces the complete live configuration. Invalid updates leave
        // the previous snapshot untouched; generation increases on every successful update.
        static bool SetRuntimeConfig(RuntimeLogConfig config) noexcept;
        static RuntimeLogConfig GetRuntimeConfig() noexcept;
        static void ResetRuntimeConfig() noexcept;
        static bool Flush() noexcept;
        static LoggerStatistics Statistics() noexcept;
        static std::filesystem::path LogPath();

        // Registration is thread-safe and may be changed while logging is active.
        // The returned ID identifies exactly one registration for later removal.
        static LogSinkId AddSink(std::shared_ptr<ILogSink> sink) noexcept;
        static bool RemoveSink(LogSinkId id) noexcept;
        static std::size_t SinkCount() noexcept;

    private:
        static void WriterLoop() noexcept;
    };
}
