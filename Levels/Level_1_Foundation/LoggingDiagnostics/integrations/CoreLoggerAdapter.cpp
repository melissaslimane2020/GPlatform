#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

#include <algorithm>
#include <codecvt>
#include <locale>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
namespace
{
    using Diagnostics::DiagnosticResult;
    using Diagnostics::DiagnosticSeverity;
    using DiagnosticLogRecord = Diagnostics::LogRecord;

    std::mutex g_sinksMutex;
    std::unordered_map<LogSinkId, std::shared_ptr<ILogSink>> g_sinks;
    LogSinkId g_nextSinkId{1};

    std::string ToUtf8(std::wstring_view value)
    {
        if (value.empty()) return {};
        try
        {
            std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;
            return converter.to_bytes(value.data(), value.data() + value.size());
        }
        catch (...) { return {}; }
    }

    std::wstring FromUtf8(const std::string& value)
    {
        if (value.empty()) return {};
        try
        {
            std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;
            return converter.from_bytes(value);
        }
        catch (...) { return L"[invalid UTF-8]"; }
    }

    DiagnosticSeverity ToDiagnosticSeverity(LogLevel level) noexcept
    {
        switch (level)
        {
        case LogLevel::Trace: return DiagnosticSeverity::Trace;
        case LogLevel::Debug: return DiagnosticSeverity::Debug;
        case LogLevel::Info: return DiagnosticSeverity::Info;
        case LogLevel::Warning: return DiagnosticSeverity::Warning;
        case LogLevel::Error: return DiagnosticSeverity::Error;
        case LogLevel::Fatal: return DiagnosticSeverity::Critical;
        }
        return DiagnosticSeverity::Info;
    }

    LogLevel ToEditorSeverity(DiagnosticSeverity level) noexcept
    {
        switch (level)
        {
        case DiagnosticSeverity::Trace: return LogLevel::Trace;
        case DiagnosticSeverity::Debug: return LogLevel::Debug;
        case DiagnosticSeverity::Info: return LogLevel::Info;
        case DiagnosticSeverity::Warning: return LogLevel::Warning;
        case DiagnosticSeverity::Error: return LogLevel::Error;
        case DiagnosticSeverity::Critical: return LogLevel::Fatal;
        case DiagnosticSeverity::Off: return LogLevel::Info;
        }
        return LogLevel::Info;
    }

    class EditorSinkBridge final : public Diagnostics::ILogSink
    {
    public:
        DiagnosticResult<void> Write(const DiagnosticLogRecord& source) override
        {
            LogRecord record;
            record.timestamp = source.timestamp;
            record.level = ToEditorSeverity(source.severity);
            record.sequence = source.sequence;
            record.subsystem = FromUtf8(source.context.component.empty()
                ? source.category : source.context.component);
            record.source = FromUtf8(source.file);
            record.category = FromUtf8(source.category);
            record.message = FromUtf8(source.message);
            // The viewer export path formats timestamp and severity from the original record.
                LevelName(record.level) + L"] " + record.message + L"\r\n";

            std::vector<std::shared_ptr<ILogSink>> sinks;
            {
                std::lock_guard lock(g_sinksMutex);
                sinks.reserve(g_sinks.size());
                for (const auto& entry : g_sinks) sinks.push_back(entry.second);
            }
            for (const auto& sink : sinks)
            {
                try { (void)sink->Write(record); }
                catch (...) { /* A presentation sink must not break logging. */ }
            }
            return {};
        }

        DiagnosticResult<void> Flush() override
        {
            std::vector<std::shared_ptr<ILogSink>> sinks;
            {
                std::lock_guard lock(g_sinksMutex);
                sinks.reserve(g_sinks.size());
                for (const auto& entry : g_sinks) sinks.push_back(entry.second);
            }
            for (const auto& sink : sinks)
            {
                try { (void)sink->Flush(); }
                catch (...) {}
            }
            return {};
        }

    private:
        static const wchar_t* LevelName(LogLevel level) noexcept
        {
            switch (level)
            {
            case LogLevel::Trace: return L"TRACE";
            case LogLevel::Debug: return L"DEBUG";
            case LogLevel::Info: return L"INFO";
            case LogLevel::Warning: return L"WARNING";
            case LogLevel::Error: return L"ERROR";
            case LogLevel::Fatal: return L"FATAL";
            }
            return L"UNKNOWN";
        }
    };

    std::shared_ptr<EditorSinkBridge> Bridge()
    {
        static auto bridge = std::make_shared<EditorSinkBridge>();
        return bridge;
    }

    bool EnsureCanonicalLogger() noexcept
    {
        try
        {
            auto& service = Diagnostics::DiagnosticsService::Instance();
            if (!service.Initialize()) return false;
            return static_cast<bool>(service.Logs().AddSink(Bridge()));
        }
        catch (...) { return false; }
    }
}

void Logger::Write(LogLevel level, const wchar_t* message)
{
    Write(level, message ? std::wstring_view(message) : std::wstring_view{});
}

void Logger::Write(LogLevel level, std::wstring_view message)
{
    try
    {
        if (!EnsureCanonicalLogger()) return;
        DiagnosticLogRecord record;
        record.severity = ToDiagnosticSeverity(level);
        record.category = "Editor";
        record.context.component = "WindowsEditorHost";
        record.message = ToUtf8(message);
        (void)Diagnostics::DiagnosticsService::Instance().Logs().Log(std::move(record));
    }
    catch (...) { /* Logging must never terminate an editor command path. */ }
}

LogSinkId Logger::AddSink(std::shared_ptr<ILogSink> sink)
{
    if (!sink || !EnsureCanonicalLogger()) return 0;
    std::lock_guard lock(g_sinksMutex);
    const auto id = g_nextSinkId++;
    if (id == 0) return 0;
    g_sinks.emplace(id, std::move(sink));
    return id;
}

bool Logger::RemoveSink(LogSinkId id) noexcept
{
    if (id == 0) return false;
    std::lock_guard lock(g_sinksMutex);
    return g_sinks.erase(id) != 0;
}

LogStatistics Logger::Statistics() noexcept
{
    try
    {
        if (!EnsureCanonicalLogger()) return {};
        const auto stats = Diagnostics::DiagnosticsService::Instance().Logs().Statistics();
        return { stats.accepted, stats.dropped, stats.queued, stats.capacity };
    }
    catch (...) { return {}; }
}
}
