#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Core/TraceContext.hpp"

#include <Windows.h>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace
{
    void Require(bool value, const char* message)
    {
        if (!value) { OutputDebugStringA(message); OutputDebugStringA("\n"); std::abort(); }
    }
    class Capture final : public GPlatform::Core::ILogSink
    {
    public:
        bool Write(const GPlatform::Core::LogRecord& record) noexcept override
        {
            std::lock_guard lock(mutex);
            captured = record;
            return true;
        }
        bool Flush() noexcept override { return true; }
        std::mutex mutex;
        GPlatform::Core::LogRecord captured;
    };
}
int main()
{
    using namespace GPlatform::Core;
    const auto empty = TraceContext::Current();
    Require(!empty.Valid(), "Trace context unexpectedly leaked into the test thread.");
    TraceContextSnapshot root;
    std::function<TraceContextSnapshot()> bound;
    {
        TraceSpan operation("AssetImport", "asset-import-42");
        bound = BindTraceContext([&] { return TraceContext::Current(); });
        root = operation.Context();
        Require(root.Valid() && root.parentSpanId.empty(), "Root span was not initialized correctly.");
        {
            TraceSpan child("DecodeMesh");
            const auto nested = TraceContext::Current();
            Require(nested.traceId == root.traceId, "Child span changed the trace ID.");
            Require(nested.correlationId == "asset-import-42", "Child span lost the correlation ID.");
            Require(nested.parentSpanId == root.spanId, "Child span did not link to its parent.");
            Require(nested.spanId != root.spanId, "Child span reused its parent's span ID.");
        }
        Require(TraceContext::Current().spanId == root.spanId, "Child destruction did not restore parent context.");
    }
    Require(!TraceContext::Current().Valid(), "Root destruction did not restore empty context.");

    const auto propagated = bound();
    Require(propagated.traceId == root.traceId && propagated.correlationId == root.correlationId,
        "Captured trace context was not propagated to the executing callable.");

    Require(Logger::Initialize(), "Logger initialization failed.");
    auto sink = std::make_shared<Capture>();
    const auto sinkId = Logger::AddSink(sink);
    Require(sinkId != 0, "Could not register trace capture sink.");
    {
        TraceSpan operation("LogCorrelation", "correlation-log-test");
        Logger::Write(LogLevel::Info, L"trace-context-record", L"Tests", L"Tracing", L"Core");
        Require(Logger::Flush(), "Logger failed to flush trace context record.");
    }
    {
        std::lock_guard lock(sink->mutex);
        Require(sink->captured.traceId == root.traceId || !sink->captured.traceId.empty(),
            "Logger omitted trace ID.");
        Require(sink->captured.spanId.size() == 32, "Logger omitted span ID.");
        Require(sink->captured.correlationId == "correlation-log-test", "Logger omitted correlation ID.");
    }
    Require(Logger::RemoveSink(sinkId), "Could not remove trace capture sink.");
    Logger::Shutdown();
    return 0;
}
