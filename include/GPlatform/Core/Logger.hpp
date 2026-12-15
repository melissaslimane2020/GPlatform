#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Core
{
    enum class LogLevel
    {
        Trace = 0,
        Debug = 1,
        Info = 2,
        Warning = 3,
        Error = 4,
        Fatal = 5
    };

    struct LogFilter final
    {
        LogLevel minimumLevel = LogLevel::Info;
        LogLevel maximumLevel = LogLevel::Fatal;
        // Empty include lists mean "all". Exclude lists always take precedence.
        std::vector<std::wstring> includedSources;
        std::vector<std::wstring> excludedSources;
        std::vector<std::wstring> includedCategories;
        std::vector<std::wstring> excludedCategories;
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

        // Opens the persistent log and starts the dedicated writer thread.
        static bool Initialize();
        // Drains every accepted record, flushes the file, then joins the writer.
        static void Shutdown() noexcept;
        // Enqueues a record. Normal traffic never performs file I/O on the caller.
        static void Write(LogLevel level, std::wstring_view message) noexcept;
        // Source and category are evaluated by the filtering engine before enqueue.
        static void Write(LogLevel level, std::wstring_view message,
            std::wstring_view source, std::wstring_view category) noexcept;
        // Replaces the immutable filter snapshot atomically; safe during concurrent writes.
        static bool SetFilter(LogFilter filter) noexcept;
        static void ResetFilter() noexcept;
        static LogFilter GetFilter();
        // Waits until all records accepted before the call have reached the file.
        static bool Flush() noexcept;
        static LoggerStatistics Statistics() noexcept;
        static std::filesystem::path LogPath();

    private:
        static void WriterLoop() noexcept;
    };
}
