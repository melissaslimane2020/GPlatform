#pragma once

#include "GPlatform/Diagnostics/Export.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace GPlatform::Core
{
    // Compatibility surface for editor code. All writes are forwarded to the
    // canonical Level 1 DiagnosticsService; this is not a second logger.
    enum class LogLevel : std::uint8_t
    {
        Trace, Debug, Info, Warning, Error, Fatal
    };

    struct LogRecord
    {
        std::chrono::system_clock::time_point timestamp{};
        LogLevel level{LogLevel::Info};
        std::uint64_t sequence{};
        std::wstring subsystem;
        std::wstring source;
        std::wstring category;
        std::wstring message;
        std::wstring formattedMessage;
    };

    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual bool Write(const LogRecord& record) = 0;
        virtual bool Flush() = 0;
    };

    using LogSinkId = std::uint64_t;

    struct LogStatistics
    {
        std::uint64_t accepted{};
        std::uint64_t dropped{};
        std::size_t queued{};
        std::size_t capacity{};
    };

    class GPLATFORM_DIAGNOSTICS_API Logger final
    {
    public:
        static void Write(LogLevel level, const wchar_t* message);
        static void Write(LogLevel level, std::wstring_view message);
        static LogSinkId AddSink(std::shared_ptr<ILogSink> sink);
        static bool RemoveSink(LogSinkId id) noexcept;
        static LogStatistics Statistics() noexcept;
    };
}
