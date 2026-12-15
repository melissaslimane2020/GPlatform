#include "GPlatform/Core/Logger.hpp"

#include <Windows.h>

#include <condition_variable>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace GPlatform::Core
{
    namespace
    {
        constexpr std::size_t QueueCapacity = 8192;

        struct LoggerState final
        {
            std::mutex mutex;
            std::mutex lifecycleMutex;
            std::condition_variable hasWork;
            std::condition_variable hasSpace;
            std::condition_variable drained;
            std::deque<std::pair<LogLevel, std::wstring>> queue;
            std::ofstream file;
            std::mutex fileMutex;
            std::thread writer;
            std::filesystem::path path;
            std::uint64_t accepted = 0;
            std::uint64_t written = 0;
            std::uint64_t dropped = 0;
            bool running = false;
            bool stopping = false;
            bool writing = false;
        };

        LoggerState& State()
        {
            static LoggerState state;
            return state;
        }

        std::wstring FormatLine(const LogLevel level, const std::wstring& message)
        {
            const std::time_t now = std::time(nullptr);
            std::tm localTime{};
            localtime_s(&localTime, &now);

            const wchar_t* label = L"INFO";
            switch (level)
            {
            case LogLevel::Warning: label = L"WARN"; break;
            case LogLevel::Error: label = L"ERROR"; break;
            default: break;
            }

            wchar_t timestamp[32]{};
            std::wstring line;
            line.reserve(message.size() + 48);
            line += L"[";
            if (std::wcsftime(timestamp, std::size(timestamp), L"%Y-%m-%d %H:%M:%S", &localTime) > 0)
                line += timestamp;
            line += L"] [";
            line += label;
            line += L"] ";
            line += message;
            line += L"\r\n";
            return line;
        }

        bool WriteUtf8(std::ofstream& file, const std::wstring& line)
        {
            if (line.empty()) return true;
            const int sourceLength = static_cast<int>(line.size());
            const int byteCount = WideCharToMultiByte(
                CP_UTF8, WC_ERR_INVALID_CHARS, line.data(), sourceLength,
                nullptr, 0, nullptr, nullptr);
            if (byteCount <= 0) return false;

            std::string utf8(static_cast<std::size_t>(byteCount), '\0');
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, line.data(), sourceLength,
                utf8.data(), byteCount, nullptr, nullptr) != byteCount)
                return false;

            file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
            return file.good();
        }
    }

    bool Logger::Initialize()
    {
        auto& state = State();
        std::lock_guard lifecycleLock(state.lifecycleMutex);
        std::unique_lock lock(state.mutex);
        if (state.running) return true;
        if (state.writer.joinable()) return false;

        std::size_t environmentSize = 0;
        wchar_t* environmentValue = nullptr;
        if (_wdupenv_s(&environmentValue, &environmentSize, L"LOCALAPPDATA") != 0)
            return false;
        const std::unique_ptr<wchar_t, decltype(&std::free)> localAppData(environmentValue, &std::free);
        if (!localAppData || *localAppData == L'\0')
            return false;

        const auto directory = std::filesystem::path(localAppData.get()) / L"GPlatform" / L"Logs";
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return false;

        state.path = directory / L"editor.log";
        state.file.open(state.path, std::ios::out | std::ios::app | std::ios::binary);
        if (!state.file.is_open()) return false;

        state.queue.clear();
        state.accepted = 0;
        state.written = 0;
        state.dropped = 0;
        state.stopping = false;
        state.writing = false;
        try
        {
            state.writer = std::thread(&Logger::WriterLoop);
            state.running = true;
            return true;
        }
        catch (...)
        {
            state.file.close();
            return false;
        }
    }

    void Logger::Write(const LogLevel level, const std::wstring_view message) noexcept
    {
        try
        {
            auto& state = State();
            std::unique_lock lock(state.mutex);
            if (!state.running || state.stopping)
            {
                lock.unlock();
                std::wstring fallback = L"[GPlatform] ";
                if (!message.empty()) fallback.append(message.data(), message.size());
                fallback.push_back(L'\n');
                OutputDebugStringW(fallback.c_str());
                return;
            }

            // Keep the queue bounded. Informational traffic is shed under overload;
            // warnings/errors wait for capacity so important diagnostics are preserved.
            if (level == LogLevel::Info)
            {
                if (state.queue.size() >= QueueCapacity)
                {
                    ++state.dropped;
                    return;
                }
            }
            else
            {
                state.hasSpace.wait(lock, [&state]
                {
                    return state.queue.size() < QueueCapacity || state.stopping || !state.running;
                });
                if (state.stopping || !state.running)
                {
                    ++state.dropped;
                    return;
                }
            }

            std::wstring ownedMessage;
            if (!message.empty()) ownedMessage.assign(message.data(), message.size());
            state.queue.emplace_back(level, std::move(ownedMessage));
            ++state.accepted;
            lock.unlock();
            state.hasWork.notify_one();
        }
        catch (...)
        {
            OutputDebugStringW(L"[GPlatform] Failed to enqueue a log record.\n");
        }
    }

    void Logger::WriterLoop() noexcept
    {
        auto& state = State();
        for (;;)
        {
            std::pair<LogLevel, std::wstring> record;
            {
                std::unique_lock lock(state.mutex);
                state.hasWork.wait(lock, [&state]
                {
                    return state.stopping || !state.queue.empty();
                });
                if (state.queue.empty() && state.stopping)
                    break;

                record = std::move(state.queue.front());
                state.queue.pop_front();
                state.writing = true;
                state.hasSpace.notify_all();
            }

            bool persisted = false;
            try
            {
                const auto line = FormatLine(record.first, record.second);
                {
                    std::lock_guard fileLock(state.fileMutex);
                    persisted = WriteUtf8(state.file, line);
                }
                OutputDebugStringW(line.c_str());
            }
            catch (...)
            {
                OutputDebugStringW(L"[GPlatform] Log writer failed to format or persist a record.\n");
            }

            {
                std::lock_guard lock(state.mutex);
                if (persisted) ++state.written;
                else ++state.dropped;
                state.writing = false;
                if (state.queue.empty()) state.drained.notify_all();
            }
        }

        try
        {
            std::lock_guard fileLock(state.fileMutex);
            state.file.flush();
        }
        catch (...) {}
        {
            std::lock_guard lock(state.mutex);
            state.running = false;
            state.writing = false;
            state.drained.notify_all();
            state.hasSpace.notify_all();
        }
    }

    bool Logger::Flush() noexcept
    {
        try
        {
            auto& state = State();
            std::unique_lock lock(state.mutex);
            if (!state.running)
                return !state.file.is_open();
            state.drained.wait(lock, [&state]
            {
                return state.queue.empty() && !state.writing;
            });
            lock.unlock();
            std::lock_guard fileLock(state.fileMutex);
            state.file.flush();
            return state.file.good();
        }
        catch (...)
        {
            return false;
        }
    }

    void Logger::Shutdown() noexcept
    {
        try
        {
            auto& state = State();
            std::lock_guard lifecycleLock(state.lifecycleMutex);
            {
                std::lock_guard lock(state.mutex);
                if (!state.writer.joinable())
                {
                    std::lock_guard fileLock(state.fileMutex);
                    if (state.file.is_open()) state.file.close();
                    state.running = false;
                    return;
                }
                state.stopping = true;
            }
            state.hasWork.notify_all();
            state.hasSpace.notify_all();
            state.writer.join();
            std::lock_guard lock(state.mutex);
            {
                std::lock_guard fileLock(state.fileMutex);
                if (state.file.is_open()) state.file.close();
            }
            state.stopping = false;
        }
        catch (...)
        {
            OutputDebugStringW(L"[GPlatform] Logger shutdown encountered an unexpected failure.\n");
        }
    }

    LoggerStatistics Logger::Statistics() noexcept
    {
        auto& state = State();
        std::lock_guard lock(state.mutex);
        return { state.accepted, state.written, state.dropped, state.queue.size(),
            QueueCapacity, state.running };
    }

    std::filesystem::path Logger::LogPath()
    {
        auto& state = State();
        std::lock_guard lock(state.mutex);
        return state.path;
    }
}
