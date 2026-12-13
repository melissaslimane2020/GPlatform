#pragma once

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>

namespace GPlatform::Core
{
    enum class LogLevel
    {
        Info,
        Warning,
        Error
    };

    class Logger final
    {
    public:
        Logger() = delete;

        static bool Initialize();
        static void Shutdown() noexcept;
        static void Write(LogLevel level, std::wstring_view message) noexcept;

    private:
        static std::mutex s_mutex;
        static std::ofstream s_file;
    };
}
