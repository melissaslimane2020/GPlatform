#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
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
    };

    // A sink is invoked only by the logger's writer thread. Implementations must
    // not call Logger::Flush/Shutdown from Write or Flush.
    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual bool Write(const LogRecord& record) noexcept = 0;
        virtual bool Flush() noexcept = 0;
    };

    using LogSinkId = std::uint64_t;

    // Writes Unicode records to the process console. When stdout is redirected,
    // UTF-8 bytes are written instead of attempting console-only APIs.
    class ConsoleLogSink final : public ILogSink
    {
    public:
        bool Write(const LogRecord& record) noexcept override;
        bool Flush() noexcept override;
    private:
        std::mutex* MutexAddress() noexcept;
    };

    struct LogFilter final
    {
        LogLevel minimumLevel = LogLevel::Info;
        LogLevel maximumLevel = LogLevel::Fatal;
        std::vector<std::wstring> includedSources;
        std::vector<std::wstring> excludedSources;
        std::vector<std::wstring> includedCategories;
        std::vector<std::wstring> excludedCategories;
    };

    struct LogRotationPolicy final
    {
        std::uintmax_t maximumFileBytes = 10u * 1024u * 1024u;
        std::size_t maximumArchives = 5;
        bool rotateDaily = true;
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
    };

    class Logger final
    {
    public:
        Logger() = delete;
        static bool Initialize();
        static void Shutdown() noexcept;
        static void Write(LogLevel level, std::wstring_view message) noexcept;
        static void Write(LogLevel level, std::wstring_view message,
            std::wstring_view source, std::wstring_view category) noexcept;
        static bool SetFilter(LogFilter filter) noexcept;
        static void ResetFilter() noexcept;
        static bool SetRotationPolicy(LogRotationPolicy policy) noexcept;
        static LogRotationPolicy GetRotationPolicy() noexcept;
        static LogFilter GetFilter();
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
