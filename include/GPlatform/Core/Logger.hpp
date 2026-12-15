#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace GPlatform::Core
{
    enum class LogLevel
    {
        Info,
        Warning,
        Error
    };

    struct LoggerStatistics final
    {
        std::uint64_t accepted = 0;
        std::uint64_t written = 0;
        std::uint64_t dropped = 0;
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
        // Waits until all records accepted before the call have reached the file.
        static bool Flush() noexcept;
        static LoggerStatistics Statistics() noexcept;
        static std::filesystem::path LogPath();

    private:
        static void WriterLoop() noexcept;
    };
}
