#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

#include <atomic>
#include <cassert>
#include <memory>

namespace
{
    class CaptureSink final : public GPlatform::Core::ILogSink
    {
    public:
        bool Write(const GPlatform::Core::LogRecord& record) override
        {
            lastSequence.store(record.sequence, std::memory_order_relaxed);
            writes.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        bool Flush() override { return true; }

        std::atomic<unsigned> writes{};
        std::atomic<std::uint64_t> lastSequence{};
    };
}

int main()
{
    using namespace GPlatform;
    auto sink = std::make_shared<CaptureSink>();
    const auto id = Core::Logger::AddSink(sink);
    assert(id != 0);

    Core::Logger::Write(Core::LogLevel::Info, L"compatibility bridge test");
    auto& diagnostics = Diagnostics::DiagnosticsService::Instance();
    assert(diagnostics.Logs().Flush());
    assert(sink->writes.load(std::memory_order_relaxed) == 1);
    assert(sink->lastSequence.load(std::memory_order_relaxed) != 0);

    Diagnostics::LogRecord nativeRecord;
    nativeRecord.severity = Diagnostics::DiagnosticSeverity::Warning;
    nativeRecord.category = "NativeDiagnostics";
    nativeRecord.message = "direct canonical logger test";
    assert(diagnostics.Logs().Log(std::move(nativeRecord)));
    assert(diagnostics.Logs().Flush());
    assert(sink->writes.load(std::memory_order_relaxed) == 2);

    assert(Core::Logger::RemoveSink(id));
    Core::Logger::Write(Core::LogLevel::Error, L"must not reach removed sink");
    assert(diagnostics.Logs().Flush());
    assert(sink->writes.load(std::memory_order_relaxed) == 2);

    assert(!Core::Logger::RemoveSink(id));
    assert(diagnostics.Shutdown());
    return 0;
}
