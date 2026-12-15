#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Core/TraceContext.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cwchar>
#include <cwctype>
#include <limits>
#include <condition_variable>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    namespace
    {
        constexpr std::size_t QueueCapacity = 8192;
        struct QueuedRecord final
        {
            LogLevel level{};
            std::wstring message;
            std::wstring source;
            std::wstring category;
            std::chrono::system_clock::time_point timestamp{};
            std::uint64_t threadId = 0;
            std::wstring subsystem;
            TraceContextSnapshot trace;
            std::uint64_t redactedValues = 0;
        };
        struct SinkRegistration final
        {
            LogSinkId id = 0;
            std::shared_ptr<ILogSink> sink;
        };
        struct LoggerState final
        {
            std::mutex mutex;
            std::mutex lifecycleMutex;
            std::condition_variable hasWork;
            std::condition_variable hasSpace;
            std::condition_variable drained;
            std::deque<QueuedRecord> queue;
            std::ofstream file;
            std::mutex fileMutex;
            std::mutex configMutex;
            std::thread writer;
            std::filesystem::path path;
            std::shared_ptr<const RuntimeLogConfig> runtimeConfig = std::make_shared<const RuntimeLogConfig>();
            std::uintmax_t activeBytes = 0;
            std::wstring activeDate;
            std::uint64_t accepted = 0, written = 0, dropped = 0, filtered = 0;
            std::atomic<std::uint64_t> retentionDeletedFiles{ 0 }, retentionDeletedBytes{ 0 };
            std::atomic<std::uint64_t> retentionProtectedFiles{ 0 }, retentionErrors{ 0 };
            std::atomic<std::uint64_t> lastRetentionSweepUnixSeconds{ 0 };
            std::uint64_t redactedValues = 0;
            std::vector<SinkRegistration> sinks;
            LogSinkId nextSinkId = 1;
            bool running = false, stopping = false, writing = false;
        };
        LoggerState& State() { static LoggerState state; return state; }

        wchar_t Lower(wchar_t value) noexcept { return static_cast<wchar_t>(std::towlower(value)); }
        bool EqualInsensitive(std::wstring_view text, std::size_t offset, std::wstring_view token) noexcept
        {
            if (offset + token.size() > text.size()) return false;
            for (std::size_t i = 0; i < token.size(); ++i)
                if (Lower(text[offset + i]) != Lower(token[i])) return false;
            return true;
        }
        bool IsSecretBoundary(wchar_t value) noexcept
        { return !std::iswalnum(value) && value != L'_'; }

        std::wstring RedactSensitiveText(std::wstring_view input, std::uint64_t& redactedValues)
        {
            constexpr std::size_t MaximumLogFieldLength = 65536;
            std::wstring output(input.substr(0, MaximumLogFieldLength));
            if (input.size() > MaximumLogFieldLength) output += L" [TRUNCATED]";
            constexpr std::wstring_view marker = L"[REDACTED]";
            const std::wstring_view keys[] = {
                L"authorization", L"proxy-authorization", L"set-cookie", L"cookie",
                L"client_secret", L"client-secret", L"clientSecret", L"refresh_token", L"refresh-token", L"refreshToken",
                L"access_token", L"access-token", L"accessToken", L"id_token", L"id-token",
                L"api_key", L"api-key", L"apiKey", L"apikey", L"x-api-key",
                L"secret_key", L"secret-key", L"secret_access_key", L"aws_secret_access_key",
                L"aws_access_key_id", L"access_key", L"access-key",
                L"private_key", L"private-key", L"privateKey", L"password", L"passwd", L"pwd",
                L"token", L"secret", L"credential", L"sessionid", L"session_id", L"sessionId"
            };
            auto replaceValue = [&](std::size_t begin, std::size_t end)
            {
                if (begin >= end || end > output.size()) return;
                output.replace(begin, end - begin, marker);
                ++redactedValues;
            };

            for (std::size_t i = 0; i < output.size();)
            {
                bool replaced = false;
                if (EqualInsensitive(output, i, L"-----BEGIN ") &&
                    output.find(L"PRIVATE KEY-----", i) != std::wstring::npos)
                {
                    const auto endHeader = output.find(L"-----", i + 11);
                    const auto endMarker = output.find(L"-----END ", endHeader == std::wstring::npos ? i : endHeader);
                    const auto endBlock = endMarker == std::wstring::npos ? std::wstring::npos : output.find(L"-----", endMarker + 9);
                    if (endBlock != std::wstring::npos)
                    {
                        replaceValue(i, endBlock + 5);
                        i += marker.size();
                        continue;
                    }
                }
                if (EqualInsensitive(output, i, L"bearer ") || EqualInsensitive(output, i, L"basic "))
                {
                    const auto begin = i + (EqualInsensitive(output, i, L"bearer ") ? 7 : 6);
                    auto end = begin;
                    while (end < output.size() && output[end] != L' ' && output[end] != L'\t' &&
                        output[end] != L'\r' && output[end] != L'\n' && output[end] != L',' &&
                        output[end] != L';' && output[end] != L'"' && output[end] != L'\'')
                        ++end;
                    if (end > begin)
                    {
                        replaceValue(begin, end);
                        i = begin + marker.size();
                        continue;
                    }
                }
                for (const auto key : keys)
                {
                    if (!EqualInsensitive(output, i, key)) continue;
                    if (i > 0 && !IsSecretBoundary(output[i - 1])) continue;
                    std::size_t separator = i + key.size();
                    while (separator < output.size() &&
                        (output[separator] == L' ' || output[separator] == L'\t' ||
                         output[separator] == L'"' || output[separator] == L'\''))
                        ++separator;
                    if (separator >= output.size() ||
                        (output[separator] != L':' && output[separator] != L'=')) continue;
                    std::size_t begin = separator + 1;
                    while (begin < output.size() &&
                        (output[begin] == L' ' || output[begin] == L'\t' ||
                         output[begin] == L'"' || output[begin] == L'\''))
                        ++begin;
                    if (begin >= output.size()) continue;
                    const bool header = EqualInsensitive(output, i, L"authorization") ||
                        EqualInsensitive(output, i, L"proxy-authorization") ||
                        EqualInsensitive(output, i, L"cookie") || EqualInsensitive(output, i, L"set-cookie");
                    const wchar_t quote = (separator + 1 < output.size() &&
                        (output[separator + 1] == L'"' || output[separator + 1] == L'\''))
                        ? output[separator + 1] : L'\0';
                    std::size_t end = begin;
                    if (quote != L'\0')
                    {
                        end = output.find(quote, begin);
                        if (end == std::wstring::npos) end = output.size();
                    }
                    else
                    {
                        while (end < output.size() && output[end] != L'\r' && output[end] != L'\n' &&
                            (header || (output[end] != L' ' && output[end] != L'\t' &&
                             output[end] != L',' && output[end] != L';' && output[end] != L'&' &&
                             output[end] != L'"' && output[end] != L'\'')))
                            ++end;
                    }
                    if (end > begin)
                    {
                        replaceValue(begin, end);
                        i = begin + marker.size();
                        replaced = true;
                        break;
                    }
                }
                if (replaced) continue;
                if (std::iswalnum(output[i]) || output[i] == L'_' || output[i] == L'-')
                {
                    std::size_t end = i, segmentLength = 0;
                    unsigned int dots = 0;
                    bool longSegments = true;
                    while (end < output.size())
                    {
                        const wchar_t ch = output[end];
                        if (std::iswalnum(ch) || ch == L'_' || ch == L'-')
                        { ++segmentLength; ++end; continue; }
                        if (ch == L'.' && dots < 2)
                        { if (segmentLength < 8) longSegments = false; segmentLength = 0; ++dots; ++end; continue; }
                        break;
                    }
                    if (dots == 2 && segmentLength >= 8 && longSegments)
                    {
                        replaceValue(i, end);
                        i += marker.size();
                        continue;
                    }
                }
                ++i;
            }
            return output;
        }

        std::wstring FormatLine(const LogRecord& record)
        {
            const auto timestamp = record.timestamp.time_since_epoch().count() == 0
                ? std::chrono::system_clock::now() : record.timestamp;
            const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                timestamp.time_since_epoch());
            const auto seconds = std::chrono::system_clock::to_time_t(timestamp);
            std::tm utcTime{};
            gmtime_s(&utcTime, &seconds);
            const wchar_t* label = L"INFO";
            switch (record.level)
            {
            case LogLevel::Trace: label = L"TRACE"; break;
            case LogLevel::Debug: label = L"DEBUG"; break;
            case LogLevel::Warning: label = L"WARN"; break;
            case LogLevel::Error: label = L"ERROR"; break;
            case LogLevel::Fatal: label = L"FATAL"; break;
            default: break;
            }
            std::wostringstream line;
            line << L"["
                << std::put_time(&utcTime, L"%Y-%m-%dT%H:%M:%S")
                << L"." << std::setw(3) << std::setfill(L'0')
                << (milliseconds.count() % 1000)
                << L"Z] [" << label << L"] [thread=" << record.threadId
                << L"] [subsystem=" << record.subsystem
                << L"] [trace=" << std::wstring(record.traceId.begin(), record.traceId.end())
                << L"] [span=" << std::wstring(record.spanId.begin(), record.spanId.end())
                << L"] [parent_span=" << std::wstring(record.parentSpanId.begin(), record.parentSpanId.end())
                << L"] [correlation=" << std::wstring(record.correlationId.begin(), record.correlationId.end())
                << L"] [source=" << record.source
                << L"] [category=" << record.category << L"] "
                << record.message << L"\r\n";
            return line.str();
        }
        bool ContainsInsensitive(const std::vector<std::wstring>& values, std::wstring_view value)
        {
            const std::wstring owned(value);
            return std::any_of(values.begin(), values.end(), [&owned](const std::wstring& candidate)
                { return _wcsicmp(candidate.c_str(), owned.c_str()) == 0; });
        }
        bool Matches(const LogFilter& filter, LogLevel level, std::wstring_view source,
            std::wstring_view category, std::wstring_view subsystem)
        {
            if (static_cast<int>(level) < static_cast<int>(filter.minimumLevel) ||
                static_cast<int>(level) > static_cast<int>(filter.maximumLevel)) return false;
            if (ContainsInsensitive(filter.excludedSources, source) ||
                ContainsInsensitive(filter.excludedCategories, category) ||
                ContainsInsensitive(filter.excludedSubsystems, subsystem)) return false;
            if (!filter.includedSources.empty() && !ContainsInsensitive(filter.includedSources, source)) return false;
            if (!filter.includedCategories.empty() && !ContainsInsensitive(filter.includedCategories, category)) return false;
            if (!filter.includedSubsystems.empty() && !ContainsInsensitive(filter.includedSubsystems, subsystem)) return false;
            return true;
        }

        bool ValidRuntimeConfig(const RuntimeLogConfig& config)
        {
            const auto minimum = static_cast<int>(config.filter.minimumLevel);
            const auto maximum = static_cast<int>(config.filter.maximumLevel);
            if (minimum < static_cast<int>(LogLevel::Trace) || maximum > static_cast<int>(LogLevel::Fatal) ||
                minimum > maximum || config.rotationPolicy.maximumArchives > 10000 ||
                config.retentionPolicy.maximumAge.count() < 0 ||
                config.retentionPolicy.protectedFileNames.size() > 10000) return false;
            for (const auto& name : config.retentionPolicy.protectedFileNames)
                if (name.empty() || name.find_first_of(L"/\\:") != std::wstring::npos ||
                    name == L"." || name == L"..") return false;
            for (const auto* list : { &config.filter.includedSources, &config.filter.excludedSources,
                &config.filter.includedCategories, &config.filter.excludedCategories,
                &config.filter.includedSubsystems, &config.filter.excludedSubsystems })
                if (std::any_of(list->begin(), list->end(),
                    [](const std::wstring& value) { return value.empty(); })) return false;
            return true;
        }
        std::wstring LocalDateKey(std::time_t value)
        {
            std::tm localTime{}; localtime_s(&localTime, &value);
            wchar_t buffer[16]{};
            if (std::wcsftime(buffer, std::size(buffer), L"%Y%m%d", &localTime) == 0) return {};
            return buffer;
        }
        std::wstring ArchiveTimestamp(std::time_t value)
        {
            std::tm localTime{}; localtime_s(&localTime, &value);
            std::wostringstream stream; stream << std::put_time(&localTime, L"%Y%m%d-%H%M%S");
            return stream.str();
        }
        void PruneArchives(const std::filesystem::path& activePath, std::size_t maximumArchives,
            const LogRetentionPolicy& retentionPolicy)
        {
            std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> archives;
            std::error_code error;
            for (std::filesystem::directory_iterator it(activePath.parent_path(), error), end;
                !error && it != end; it.increment(error))
            {
                if (!it->is_regular_file(error) || error) { error.clear(); continue; }
                const auto name = it->path().filename().wstring();
                if (name == L"editor.log" || name.rfind(L"editor.", 0) != 0 || it->path().extension() != L".log") continue;
                const auto modified = it->last_write_time(error);
                if (!error)
                {
                    const auto filename = it->path().filename().wstring();
                    const bool protectedFile = std::find(retentionPolicy.protectedFileNames.begin(),
                        retentionPolicy.protectedFileNames.end(), filename) != retentionPolicy.protectedFileNames.end();
                    if (!protectedFile) archives.emplace_back(modified, it->path());
                }
                error.clear();
            }
            std::sort(archives.begin(), archives.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (std::size_t i = maximumArchives; i < archives.size(); ++i)
            { std::filesystem::remove(archives[i].second, error); error.clear(); }
        }
        bool RotateActiveFile(LoggerState& state, const LogRotationPolicy& policy,
            const LogRetentionPolicy& retentionPolicy, const std::wstring& currentDate)
        {
            state.file.flush();
            if (!state.file.good()) return false;
            state.file.close();
            std::error_code error;
            const auto stamp = ArchiveTimestamp(std::time(nullptr));
            auto archive = state.path.parent_path() / (L"editor." + stamp + L".log");
            for (unsigned int suffix = 1; std::filesystem::exists(archive, error) && !error; ++suffix)
                archive = state.path.parent_path() / (L"editor." + stamp + L"-" + std::to_wstring(suffix) + L".log");
            error.clear();
            std::filesystem::rename(state.path, archive, error);
            if (error)
            { state.file.clear(); state.file.open(state.path, std::ios::out | std::ios::app | std::ios::binary); return false; }
            state.file.clear();
            state.file.open(state.path, std::ios::out | std::ios::app | std::ios::binary);
            if (!state.file.is_open())
            {
                state.file.clear(); std::filesystem::remove(state.path, error); error.clear();
                std::filesystem::rename(archive, state.path, error);
                state.file.clear(); state.file.open(state.path, std::ios::out | std::ios::app | std::ios::binary);
                return false;
            }
            const auto archiveName = archive.filename().wstring();
            const bool protectedArchive = std::find(retentionPolicy.protectedFileNames.begin(),
                retentionPolicy.protectedFileNames.end(), archiveName) != retentionPolicy.protectedFileNames.end();
            if (policy.maximumArchives == 0 && !protectedArchive)
            { std::filesystem::remove(archive, error); error.clear(); }
            else if (policy.maximumArchives > 0)
                PruneArchives(state.path, policy.maximumArchives, retentionPolicy);
            state.activeBytes = 0; state.activeDate = currentDate;
            return true;
        }
        bool IsManagedArchive(const std::filesystem::path& path)
        {
            const auto name = path.filename().wstring();
            return name.rfind(L"editor.", 0) == 0 && path.extension() == L".log" &&
                name != L"editor.log";
        }
        bool RunRetentionSweep(LoggerState& state, const std::filesystem::path& activePath,
            const LogRetentionPolicy& policy) noexcept
        {
            if (!policy.enabled || activePath.empty()) return true;
            try
            {
                struct Archive final
                {
                    std::filesystem::path path;
                    std::filesystem::file_time_type modified;
                    std::uintmax_t bytes = 0;
                    bool protectedFile = false;
                };
                std::vector<Archive> archives;
                std::error_code error;
                const auto directory = activePath.parent_path();
                const auto cutoff = std::filesystem::file_time_type::clock::now() -
                    std::chrono::duration_cast<std::filesystem::file_time_type::duration>(policy.maximumAge);
                for (std::filesystem::directory_iterator it(directory, error), end;
                    !error && it != end; it.increment(error))
                {
                    if (!it->is_regular_file(error) || error) { error.clear(); continue; }
                    const auto path = it->path();
                    if (path == activePath || !IsManagedArchive(path)) continue;
                    Archive archive;
                    archive.path = path;
                    archive.modified = it->last_write_time(error);
                    if (error) { error.clear(); state.retentionErrors.fetch_add(1); continue; }
                    archive.bytes = it->file_size(error);
                    if (error) { error.clear(); state.retentionErrors.fetch_add(1); continue; }
                    const auto filename = path.filename().wstring();
                    archive.protectedFile = std::find(policy.protectedFileNames.begin(),
                        policy.protectedFileNames.end(), filename) != policy.protectedFileNames.end();
                    archives.emplace_back(std::move(archive));
                }
                if (error) { state.retentionErrors.fetch_add(1); return false; }
                std::sort(archives.begin(), archives.end(), [](const Archive& a, const Archive& b)
                    { return a.modified < b.modified; });
                std::uintmax_t retainedBytes = 0;
                for (const auto& archive : archives)
                    retainedBytes += archive.bytes;
                bool success = true;
                for (const auto& archive : archives)
                {
                    if (archive.protectedFile)
                    {
                        state.retentionProtectedFiles.fetch_add(1);
                        continue;
                    }
                    const bool expired = archive.modified <= cutoff;
                    const bool overBudget = policy.maximumTotalBytes > 0 &&
                        retainedBytes > policy.maximumTotalBytes;
                    if (!expired && !overBudget) continue;
                    const bool removed = std::filesystem::remove(archive.path, error);
                    if (error)
                    {
                        state.retentionErrors.fetch_add(1);
                        success = false;
                        error.clear();
                        continue;
                    }
                    if (removed)
                    {
                        state.retentionDeletedFiles.fetch_add(1);
                        state.retentionDeletedBytes.fetch_add(archive.bytes);
                        retainedBytes = archive.bytes > retainedBytes ? 0 : retainedBytes - archive.bytes;
                    }
                }
                state.lastRetentionSweepUnixSeconds.store(
                    static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count()),
                    std::memory_order_release);
                return success;
            }
            catch (...) { state.retentionErrors.fetch_add(1); return false; }
        }
        bool ToUtf8(std::wstring_view value, std::string& output)
        {
            if (value.empty()) { output.clear(); return true; }
            if (value.size() > static_cast<std::size_t>(INT_MAX)) return false;
            const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (count <= 0) return false;
            output.resize(static_cast<std::size_t>(count));
            return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), output.data(), count, nullptr, nullptr) == count;
        }
        bool WriteUtf8(std::ofstream& file, const std::wstring& line)
        {
            std::string utf8;
            if (!ToUtf8(line, utf8)) return false;
            file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
            return file.good();
        }
        std::vector<std::shared_ptr<ILogSink>> SnapshotSinks(LoggerState& state)
        {
            std::vector<std::shared_ptr<ILogSink>> result;
            std::lock_guard lock(state.mutex);
            result.reserve(state.sinks.size());
            for (const auto& entry : state.sinks) result.push_back(entry.sink);
            return result;
        }
    }

    bool ConsoleLogSink::Write(const LogRecord& record) noexcept
    {
        try
        {
            const auto line = record.formattedMessage.empty() ? FormatLine(record) : record.formattedMessage;
            HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
            if (output == nullptr || output == INVALID_HANDLE_VALUE) return false;
            DWORD mode = 0;
            if (GetConsoleMode(output, &mode))
            {
                std::size_t offset = 0;
                while (offset < line.size())
                {
                    const DWORD chunk = static_cast<DWORD>((std::min)(line.size() - offset,
                        static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())));
                    DWORD written = 0;
                    if (!WriteConsoleW(output, line.data() + offset, chunk, &written, nullptr) || written == 0) return false;
                    offset += written;
                }
                return true;
            }
            std::string utf8;
            if (!ToUtf8(line, utf8)) return false;
            std::size_t offset = 0;
            while (offset < utf8.size())
            {
                const DWORD chunk = static_cast<DWORD>((std::min)(utf8.size() - offset,
                    static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())));
                DWORD written = 0;
                if (!WriteFile(output, utf8.data() + offset, chunk, &written, nullptr) || written == 0) return false;
                offset += written;
            }
            return true;
        }
        catch (...) { return false; }
    }
    bool ConsoleLogSink::Flush() noexcept
    {
        HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output == nullptr || output == INVALID_HANDLE_VALUE) return false;
        DWORD mode = 0;
        return GetConsoleMode(output, &mode) != FALSE || FlushFileBuffers(output) != FALSE;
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
        if (_wdupenv_s(&environmentValue, &environmentSize, L"LOCALAPPDATA") != 0) return false;
        const std::unique_ptr<wchar_t, decltype(&std::free)> localAppData(environmentValue, &std::free);
        if (!localAppData || *localAppData == L'\0') return false;
        const auto directory = std::filesystem::path(localAppData.get()) / L"GPlatform" / L"Logs";
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        if (error) return false;
        state.path = directory / L"editor.log";
        state.file.open(state.path, std::ios::out | std::ios::app | std::ios::binary);
        if (!state.file.is_open()) return false;
        state.activeBytes = std::filesystem::file_size(state.path, error);
        if (error) { state.activeBytes = 0; error.clear(); }
        state.activeDate = LocalDateKey(std::time(nullptr));
        {
            const auto config = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            std::lock_guard fileLock(state.fileMutex);
            (void)RunRetentionSweep(state, state.path,
                config ? config->retentionPolicy : LogRetentionPolicy{});
        }
        state.queue.clear(); state.accepted = state.written = state.dropped = state.filtered = 0;
        state.redactedValues = 0;
        state.stopping = false; state.writing = false;
        try { state.writer = std::thread(&Logger::WriterLoop); state.running = true; return true; }
        catch (...) { state.file.close(); return false; }
    }

    void Logger::Write(LogLevel level, std::wstring_view message) noexcept
    { Write(level, message, L"General", L"General"); }

    void Logger::Write(LogLevel level, std::wstring_view message,
        std::wstring_view source, std::wstring_view category) noexcept
    { Write(level, message, source, category, source); }

    void Logger::Write(LogLevel level, std::wstring_view message,
        std::wstring_view source, std::wstring_view category, std::wstring_view subsystem) noexcept
    {
        try
        {
            auto& state = State();
            const auto config = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            if (!config || !config->enabled ||
                !Matches(config->filter, level, source, category, subsystem))
            { std::lock_guard lock(state.mutex); ++state.filtered; return; }
            QueuedRecord record;
            record.level = level;
            record.message = RedactSensitiveText(message, record.redactedValues);
            record.source = RedactSensitiveText(source, record.redactedValues);
            record.category = RedactSensitiveText(category, record.redactedValues);
            record.timestamp = std::chrono::system_clock::now();
            record.threadId = static_cast<std::uint64_t>(GetCurrentThreadId());
            record.subsystem = RedactSensitiveText(subsystem.empty() ? (source.empty() ? L"General" : source) : subsystem, record.redactedValues);
            record.trace = TraceContext::Current();
            std::unique_lock lock(state.mutex);
            if (!state.running || state.stopping)
            {
                lock.unlock();
                LogRecord fallback;
                fallback.level = record.level;
                fallback.message = std::move(record.message);
                fallback.source = std::move(record.source);
                fallback.category = std::move(record.category);
                fallback.timestamp = record.timestamp;
                fallback.threadId = record.threadId;
                fallback.subsystem = std::move(record.subsystem);
                fallback.traceId = record.trace.traceId;
                fallback.spanId = record.trace.spanId;
                fallback.parentSpanId = record.trace.parentSpanId;
                fallback.correlationId = record.trace.correlationId;
                const auto line = FormatLine(fallback);
                OutputDebugStringW(line.c_str());
                return;
            }
            if (level == LogLevel::Info)
            { if (state.queue.size() >= QueueCapacity) { ++state.dropped; return; } }
            else
            {
                state.hasSpace.wait(lock, [&state] { return state.queue.size() < QueueCapacity || state.stopping || !state.running; });
                if (state.stopping || !state.running) { ++state.dropped; return; }
            }
            state.redactedValues += record.redactedValues;
            state.queue.emplace_back(std::move(record));
            ++state.accepted;
            lock.unlock(); state.hasWork.notify_one();
        }
        catch (...) { OutputDebugStringW(L"[GPlatform] Failed to enqueue a log record.\n"); }
    }

    void Logger::WriterLoop() noexcept
    {
        auto& state = State();
        for (;;)
        {
            QueuedRecord queued;
            {
                std::unique_lock lock(state.mutex);
                const bool hasRecord = state.hasWork.wait_for(lock, std::chrono::minutes(1),
                    [&state] { return state.stopping || !state.queue.empty(); });
                if (state.queue.empty() && state.stopping) break;
                if (!hasRecord && state.queue.empty())
                {
                    lock.unlock();
                    (void)Logger::RunRetentionCleanupNow();
                    continue;
                }
                queued = std::move(state.queue.front());
                state.queue.pop_front(); state.writing = true; state.hasSpace.notify_all();
            }
            bool persisted = false;
            try
            {
                LogRecord record;
                record.level = queued.level;
                record.message = std::move(queued.message);
                record.source = std::move(queued.source);
                record.category = std::move(queued.category);
                record.timestamp = queued.timestamp;
                record.threadId = queued.threadId;
                record.subsystem = std::move(queued.subsystem);
                record.traceId = queued.trace.traceId;
                record.spanId = queued.trace.spanId;
                record.parentSpanId = queued.trace.parentSpanId;
                record.correlationId = queued.trace.correlationId;
                record.formattedMessage = FormatLine(record);
                {
                    std::lock_guard fileLock(state.fileMutex);
                    const auto date = LocalDateKey(std::time(nullptr));
                    const int requiredBytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                        record.formattedMessage.data(), static_cast<int>(record.formattedMessage.size()),
                        nullptr, 0, nullptr, nullptr);
                    const auto config = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
                    const LogRotationPolicy policy = config ? config->rotationPolicy : LogRotationPolicy{};
                    const bool dateChanged = policy.rotateDaily && !state.activeDate.empty() &&
                        !date.empty() && date != state.activeDate;
                    const bool sizeExceeded = policy.maximumFileBytes > 0 && state.activeBytes > 0 &&
                        requiredBytes > 0 && state.activeBytes + static_cast<std::uintmax_t>(requiredBytes) > policy.maximumFileBytes;
                    if ((dateChanged || sizeExceeded) && !RotateActiveFile(state, policy, config ? config->retentionPolicy : LogRetentionPolicy{}, date))
                        OutputDebugStringW(L"[GPlatform] Log rotation failed; continuing with the active log where possible.\n");
                    persisted = WriteUtf8(state.file, record.formattedMessage);
                    if (persisted && requiredBytes > 0) state.activeBytes += static_cast<std::uintmax_t>(requiredBytes);
                }
                OutputDebugStringW(record.formattedMessage.c_str());
                const auto sinks = SnapshotSinks(state);
                for (const auto& sink : sinks)
                {
                    if (!sink) continue;
                    try { (void)sink->Write(record); }
                    catch (...) { OutputDebugStringW(L"[GPlatform] A custom log sink threw while writing a record.\n"); }
                }
            }
            catch (...) { OutputDebugStringW(L"[GPlatform] Log writer failed to format or persist a record.\n"); }
            {
                std::lock_guard lock(state.mutex);
                if (persisted) ++state.written; else ++state.dropped;
                state.writing = false;
                if (state.queue.empty()) state.drained.notify_all();
            }
            const auto nowSeconds = static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count());
            const auto lastSweep = state.lastRetentionSweepUnixSeconds.load(std::memory_order_acquire);
            if (nowSeconds >= lastSweep && nowSeconds - lastSweep >= 60)
                (void)Logger::RunRetentionCleanupNow();
        }
        try
        {
            { std::lock_guard fileLock(state.fileMutex); state.file.flush(); }
            const auto sinks = SnapshotSinks(state);
            for (const auto& sink : sinks)
            {
                if (!sink) continue;
                try { (void)sink->Flush(); }
                catch (...) { OutputDebugStringW(L"[GPlatform] A custom log sink failed during shutdown flush.\n"); }
            }
        }
        catch (...) {}
        {
            std::lock_guard lock(state.mutex);
            state.running = false; state.writing = false;
            state.drained.notify_all(); state.hasSpace.notify_all();
        }
    }

    bool Logger::Flush() noexcept
    {
        try
        {
            auto& state = State();
            std::unique_lock lock(state.mutex);
            if (!state.running) return !state.file.is_open();
            state.drained.wait(lock, [&state] { return state.queue.empty() && !state.writing; });
            lock.unlock();
            { std::lock_guard fileLock(state.fileMutex); state.file.flush(); if (!state.file.good()) return false; }
            const auto sinks = SnapshotSinks(state);
            bool success = true;
            for (const auto& sink : sinks)
            {
                if (!sink) continue;
                try { if (!sink->Flush()) success = false; }
                catch (...) { success = false; }
            }
            return success;
        }
        catch (...) { return false; }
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
                { std::lock_guard fileLock(state.fileMutex); if (state.file.is_open()) state.file.close(); state.running = false; return; }
                state.stopping = true;
            }
            state.hasWork.notify_all(); state.hasSpace.notify_all();
            state.writer.join();
            std::lock_guard lock(state.mutex);
            { std::lock_guard fileLock(state.fileMutex); if (state.file.is_open()) state.file.close(); }
            state.stopping = false;
        }
        catch (...) { OutputDebugStringW(L"[GPlatform] Logger shutdown encountered an unexpected failure.\n"); }
    }

    LoggerStatistics Logger::Statistics() noexcept
    {
        auto& state = State(); std::lock_guard lock(state.mutex);
        return { state.accepted, state.written, state.dropped, state.filtered, state.queue.size(), QueueCapacity,
            state.running, state.retentionDeletedFiles.load(), state.retentionDeletedBytes.load(),
            state.retentionProtectedFiles.load(), state.retentionErrors.load(),
            state.lastRetentionSweepUnixSeconds.load(), state.redactedValues };
    }
    bool Logger::SetRuntimeConfig(RuntimeLogConfig config) noexcept
    {
        try
        {
            if (!ValidRuntimeConfig(config)) return false;
            auto& state = State();
            std::lock_guard lock(state.configMutex);
            const auto current = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            if (current && current->generation == (std::numeric_limits<std::uint64_t>::max)()) return false;
            config.generation = current ? current->generation + 1 : 1;
            auto snapshot = std::make_shared<const RuntimeLogConfig>(std::move(config));
            std::atomic_store_explicit(&state.runtimeConfig, std::move(snapshot), std::memory_order_release);
            return true;
        }
        catch (...) { return false; }
    }

    RuntimeLogConfig Logger::GetRuntimeConfig() noexcept
    {
        try
        {
            const auto snapshot = std::atomic_load_explicit(&State().runtimeConfig, std::memory_order_acquire);
            return snapshot ? *snapshot : RuntimeLogConfig{};
        }
        catch (...) { return {}; }
    }

    void Logger::ResetRuntimeConfig() noexcept
    { (void)SetRuntimeConfig(RuntimeLogConfig{}); }

    bool Logger::SetFilter(LogFilter filter) noexcept
    {
        try
        {
            auto& state = State();
            std::lock_guard lock(state.configMutex);
            const auto current = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            RuntimeLogConfig updated = current ? *current : RuntimeLogConfig{};
            updated.filter = std::move(filter);
            if (!ValidRuntimeConfig(updated) ||
                (current && current->generation == (std::numeric_limits<std::uint64_t>::max)())) return false;
            updated.generation = current ? current->generation + 1 : 1;
            std::atomic_store_explicit(&state.runtimeConfig,
                std::make_shared<const RuntimeLogConfig>(std::move(updated)), std::memory_order_release);
            return true;
        }
        catch (...) { return false; }
    }

    void Logger::ResetFilter() noexcept { (void)SetFilter(LogFilter{}); }

    LogFilter Logger::GetFilter()
    {
        const auto config = std::atomic_load_explicit(&State().runtimeConfig, std::memory_order_acquire);
        return config ? config->filter : LogFilter{};
    }

    bool Logger::SetRotationPolicy(LogRotationPolicy policy) noexcept
    {
        try
        {
            auto& state = State();
            std::lock_guard lock(state.configMutex);
            const auto current = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            RuntimeLogConfig updated = current ? *current : RuntimeLogConfig{};
            updated.rotationPolicy = policy;
            if (!ValidRuntimeConfig(updated) ||
                (current && current->generation == (std::numeric_limits<std::uint64_t>::max)())) return false;
            updated.generation = current ? current->generation + 1 : 1;
            std::atomic_store_explicit(&state.runtimeConfig,
                std::make_shared<const RuntimeLogConfig>(std::move(updated)), std::memory_order_release);
            return true;
        }
        catch (...) { return false; }
    }

    LogRotationPolicy Logger::GetRotationPolicy() noexcept
    { return GetRuntimeConfig().rotationPolicy; }

    bool Logger::SetRetentionPolicy(LogRetentionPolicy policy) noexcept
    {
        try
        {
            auto& state = State();
            std::lock_guard lock(state.configMutex);
            const auto current = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            RuntimeLogConfig updated = current ? *current : RuntimeLogConfig{};
            updated.retentionPolicy = std::move(policy);
            if (!ValidRuntimeConfig(updated) ||
                (current && current->generation == (std::numeric_limits<std::uint64_t>::max)())) return false;
            updated.generation = current ? current->generation + 1 : 1;
            std::atomic_store_explicit(&state.runtimeConfig,
                std::make_shared<const RuntimeLogConfig>(std::move(updated)), std::memory_order_release);
            return true;
        }
        catch (...) { return false; }
    }

    LogRetentionPolicy Logger::GetRetentionPolicy() noexcept
    { return GetRuntimeConfig().retentionPolicy; }

    bool Logger::RunRetentionCleanupNow() noexcept
    {
        try
        {
            auto& state = State();
            const auto config = std::atomic_load_explicit(&state.runtimeConfig, std::memory_order_acquire);
            const auto policy = config ? config->retentionPolicy : LogRetentionPolicy{};
            std::filesystem::path activePath;
            { std::lock_guard lock(state.mutex); activePath = state.path; }
            if (activePath.empty()) return false;
            std::lock_guard fileLock(state.fileMutex);
            return RunRetentionSweep(state, activePath, policy);
        }
        catch (...) { return false; }
    }
    std::filesystem::path Logger::LogPath()
    { auto& state = State(); std::lock_guard lock(state.mutex); return state.path; }

    LogSinkId Logger::AddSink(std::shared_ptr<ILogSink> sink) noexcept
    {
        if (!sink) return 0;
        try
        {
            auto& state = State();
            std::lock_guard lock(state.mutex);
            if (state.nextSinkId == 0) return 0;
            const auto id = state.nextSinkId++;
            state.sinks.push_back({ id, std::move(sink) });
            return id;
        }
        catch (...) { return 0; }
    }
    bool Logger::RemoveSink(LogSinkId id) noexcept
    {
        if (id == 0) return false;
        try
        {
            auto& state = State();
            std::lock_guard lock(state.mutex);
            const auto it = std::find_if(state.sinks.begin(), state.sinks.end(),
                [id](const SinkRegistration& entry) { return entry.id == id; });
            if (it == state.sinks.end()) return false;
            state.sinks.erase(it);
            return true;
        }
        catch (...) { return false; }
    }
    std::size_t Logger::SinkCount() noexcept
    { try { std::lock_guard lock(State().mutex); return State().sinks.size(); } catch (...) { return 0; } }
}
