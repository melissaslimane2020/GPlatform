#include "GPlatform/Core/Logger.hpp"

#include <Windows.h>
#include <cwchar>
#include <iterator>
#include <memory>

#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <string>

namespace GPlatform::Core
{
    std::mutex Logger::s_mutex;
    std::ofstream Logger::s_file;

    bool Logger::Initialize()
    {
        std::scoped_lock lock(s_mutex);

        if (s_file.is_open())
            return true;

        std::size_t environmentSize = 0;
        wchar_t* environmentValue = nullptr;
        if (_wdupenv_s(&environmentValue, &environmentSize, L"LOCALAPPDATA") != 0)
            return false;
        const std::unique_ptr<wchar_t, decltype(&std::free)> localAppData(environmentValue, &std::free);
        if (!localAppData || *localAppData == L'\0')
            return false;

        const std::filesystem::path logDirectory =
            std::filesystem::path(localAppData.get()) / L"GPlatform" / L"Logs";

        std::error_code error;
        std::filesystem::create_directories(logDirectory, error);
        if (error)
            return false;

        const auto logPath = logDirectory / L"editor.log";
        s_file.open(logPath, std::ios::out | std::ios::app);
        return s_file.is_open();
    }

    void Logger::Shutdown() noexcept
    {
        std::scoped_lock lock(s_mutex);
        if (s_file.is_open())
        {
            s_file.flush();
            s_file.close();
        }
    }

    void Logger::Write(const LogLevel level, const std::wstring_view message) noexcept
    {
        try
        {
            std::scoped_lock lock(s_mutex);

            const std::time_t now = std::time(nullptr);
            std::tm localTime{};
            localtime_s(&localTime, &now);

            const wchar_t* label = L"INFO";
            switch (level)
            {
            case LogLevel::Warning: label = L"WARN"; break;
            case LogLevel::Error:   label = L"ERROR"; break;
            default: break;
            }

            std::wstring line;
            line.reserve(message.size() + 32);
            line += L"[";
            wchar_t timestamp[32]{};
            if (std::wcsftime(timestamp, std::size(timestamp), L"%Y-%m-%d %H:%M:%S", &localTime) > 0)
                line += timestamp;
            line += L"] [";
            line += label;
            line += L"] ";
            line += message;
            line += L"\n";

            if (s_file.is_open())
            {
                // Convert the UTF-16 log line to UTF-8 for portable log inspection.
                const int byteCount = WideCharToMultiByte(
                    CP_UTF8, 0, line.data(), static_cast<int>(line.size()),
                    nullptr, 0, nullptr, nullptr);
                if (byteCount > 0)
                {
                    std::string utf8(static_cast<std::size_t>(byteCount), '\0');
                    WideCharToMultiByte(
                        CP_UTF8, 0, line.data(), static_cast<int>(line.size()),
                        utf8.data(), byteCount, nullptr, nullptr);
                    s_file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
                    s_file.flush();
                }
            }

            OutputDebugStringW(line.c_str());
        }
        catch (...)
        {
            OutputDebugStringW(L"[GPlatform] Logger failure.\n");
        }
    }
}
