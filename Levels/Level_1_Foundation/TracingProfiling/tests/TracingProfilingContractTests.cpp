#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include "GPlatform/Diagnostics/Export/ChromeTraceExporter.hpp"
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include "GPlatform/Diagnostics/Telemetry/Telemetry.hpp"
#include "Engine/Diagnostics/Trace.hpp"
#include "GPlatform/Diagnostics/Adapters/JobSystemTraceAdapter.hpp"
#include "GPlatform/Diagnostics/Adapters/EventBusTraceAdapter.hpp"
#include "GPlatform/Diagnostics/Adapters/MemoryMetricsAdapter.hpp"
#include "Engine/Memory/MemoryManager.hpp"
#include "GPlatform/Events/EventBus.hpp"
#include "GPlatform/Diagnostics/Tracing/TraceId.hpp"
#include "GPlatform/Diagnostics/Tracing/TraceContext.hpp"
#include "GPlatform/Diagnostics/Tracing/Span.hpp"
#include "GPlatform/Diagnostics/Tracing/SpanScope.hpp"
#include "GPlatform/Diagnostics/Tracing/Tracer.hpp"
#include "GPlatform/Diagnostics/Tracing/TraceExporter.hpp"
#include "GPlatform/Diagnostics/Profiling/Profiler.hpp"
#include "GPlatform/Diagnostics/Profiling/ProfileScope.hpp"
#include "GPlatform/Diagnostics/Profiling/ProfileSnapshot.hpp"

#include <atomic>
#include <cassert>
#include <cmath>
#include <functional>
#include <future>
#include <limits>
#include <thread>
#include <vector>

struct DiagnosticsTestEvent { int value{0}; };
struct DiagnosticsTestNoTraceEvent {};

int main() {
    using namespace GPlatform::Diagnostics;

    Tracer tracer(64);
    const auto empty = CurrentTraceContext();
    assert(!empty.Valid());
    TraceContext root;
    {
        SpanScope rootScope(tracer, "root");
        root = rootScope.Context();
        assert(root.Valid());
        assert(root.parentSpanId.empty());
        {
            SpanScope childScope(tracer, "child");
            const auto child = CurrentTraceContext();
            assert(child.traceId.value == root.traceId.value);
            assert(child.parentSpanId == root.spanId);
            assert(child.spanId != root.spanId);
        }
        assert(CurrentTraceContext().spanId == root.spanId);
    }
    assert(!CurrentTraceContext().Valid());

    auto span = tracer.StartSpan("single-end");
    assert(tracer.EndSpan(span));
    assert(!tracer.EndSpan(span));
    assert(tracer.Snapshot().size() == 3);

    Tracer bounded(2);
    for (int i = 0; i < 5; ++i) {
        auto item = bounded.StartSpan("bounded");
        assert(bounded.EndSpan(item));
    }
    assert(bounded.Snapshot().size() == 2);
    assert(bounded.DroppedSpans() == 3);

    Tracer concurrent(4096);
    auto shared = concurrent.StartSpan("concurrent-end");
    std::atomic<unsigned> successfulEnds{0};
    std::vector<std::thread> finishers;
    for (int i = 0; i < 16; ++i) {
        finishers.emplace_back([&] {
            if (concurrent.EndSpan(shared)) successfulEnds.fetch_add(1, std::memory_order_relaxed);
        });
    }
    for (auto& thread : finishers) thread.join();
    assert(successfulEnds.load() == 1);
    assert(concurrent.Snapshot().size() == 1);

    Tracer otherRecorder(4);
    auto crossRecorderSpan = concurrent.StartSpan("cross-recorder");
    std::atomic<unsigned> crossRecorderEnds{0};
    std::thread firstEnd([&] { if (concurrent.EndSpan(crossRecorderSpan)) ++crossRecorderEnds; });
    std::thread secondEnd([&] { if (otherRecorder.EndSpan(crossRecorderSpan)) ++crossRecorderEnds; });
    firstEnd.join();
    secondEnd.join();
    assert(crossRecorderEnds.load() == 1);

    Profiler profiler;
    profiler.Record("frame", 10.0);
    profiler.Record("frame", 20.0);
    profiler.Record("frame", -1.0);
    profiler.Record("frame", std::numeric_limits<double>::infinity());
    {
        ProfileScope scope(profiler, "scope");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto profile = profiler.Snapshot();
    const auto& frame = profile.entries.at("frame");
    assert(frame.calls == 2);
    assert(frame.totalMs == 30.0);
    assert(frame.minMs == 10.0);
    assert(frame.maxMs == 20.0);
    assert(frame.p50Ms == 10.0);
    assert(frame.p90Ms == 20.0);
    assert(frame.p95Ms == 20.0);
    assert(frame.p99Ms == 20.0);
    assert(profile.entries.at("scope").calls == 1);
    profiler.Reset();
    assert(profiler.Snapshot().entries.empty());
    Profiler boundedProfiler(1, 2);
    boundedProfiler.Record("bounded", 1.0);
    boundedProfiler.Record("bounded", 2.0);
    boundedProfiler.Record("bounded", 3.0);
    boundedProfiler.Record("second-name", 4.0);
    const auto boundedProfile = boundedProfiler.Snapshot();
    assert(boundedProfile.entries.size() == 1);
    assert(boundedProfile.entries.at("bounded").p50Ms == 2.0);
    assert(boundedProfile.entries.at("bounded").p99Ms == 3.0);
    assert(boundedProfile.droppedSamples == 1);
    assert(boundedProfile.droppedEntries == 1);

    Profiler percentileProfiler(1, 100);
    for (int sample = 1; sample <= 100; ++sample) {
        percentileProfiler.Record("distribution", static_cast<double>(sample));
    }
    const auto percentileProfile = percentileProfiler.Snapshot();
    const auto& distribution = percentileProfile.entries.at("distribution");
    assert(distribution.calls == 100);
    assert(distribution.p50Ms == 50.0);
    assert(distribution.p95Ms == 95.0);
    assert(distribution.p99Ms == 99.0);
    assert(distribution.maxMs == 100.0);

    const auto token = CaptureTraceContext();
    std::atomic<bool> propagated{false};
    {
        SpanScope scope(tracer, "capture");
        const auto captured = CaptureTraceContext();
        std::thread worker([captured, &propagated] {
            ContextScope restore(captured);
            propagated.store(CurrentTraceContext().Valid(), std::memory_order_release);
        });
        worker.join();
    }
    assert(propagated.load(std::memory_order_acquire));
    assert(!token.Valid());
    std::function<TraceContext()> boundContext;
    {
        SpanScope scope(tracer, "bound-context");
        boundContext = BindTraceContext([] { return CurrentTraceContext(); });
    }
    const auto rebound = boundContext();
    assert(rebound.Valid());
    assert(!CurrentTraceContext().Valid());


    TelemetryRecorder telemetry(2);
    assert(telemetry.Record("event.one", {{"count", std::int64_t{1}}}));
    assert(telemetry.Record("event.two", {{"ok", true}}));
    assert(telemetry.Record("event.three", {{"label", std::string("three")}}));
    const auto telemetrySnapshot = telemetry.Snapshot();
    assert(telemetrySnapshot.events.size() == 2);
    assert(telemetrySnapshot.events.front().name == "event.two");
    assert(telemetrySnapshot.dropped == 1);
    assert(telemetrySnapshot.events.front().monotonicTimestamp.time_since_epoch().count() > 0);
    assert(!telemetry.Record("bad", {{"not-finite", std::numeric_limits<double>::infinity()}}));
    assert(telemetry.Snapshot().rejected == 1);
    assert(!telemetry.Record("large", {{"payload", std::string(17000, 'x')}}));
    assert(telemetry.Snapshot().oversized == 1);
    assert(telemetry.Drain().size() == 2);
    assert(telemetry.Snapshot().events.empty());

    Engine::TraceRecorder legacyExporter;
    std::string unsafeName = "quote\"line\ncontrol";
    unsafeName.push_back(static_cast<char>(1));
    legacyExporter.add(unsafeName, 2000, 1000, std::this_thread::get_id());
    const auto json = legacyExporter.to_chrome_trace_json();
    assert(json.find("\\\"") != std::string::npos);
    assert(json.find("\\n") != std::string::npos);
    assert(json.find("\\u0001") != std::string::npos);
    assert(json.find("\"dur\":0") != std::string::npos);
    Engine::TraceRecorder boundedLegacy(2);
    boundedLegacy.add("one", 1, 2, std::this_thread::get_id());
    boundedLegacy.add("two", 2, 3, std::this_thread::get_id());
    boundedLegacy.add("three", 3, 4, std::this_thread::get_id());
    assert(boundedLegacy.snapshot().size() == 2);
    assert(boundedLegacy.dropped() == 1);

    MetricRegistry registry(3);
    auto calls = registry.GetOrCreateCounter({"gplatform.jobs.completed", "Completed jobs", "count"});
    auto active = registry.GetOrCreateGauge({"gplatform.jobs.active", "Active jobs", "count"});
    auto latency = registry.GetOrCreateHistogram({"gplatform.job.latency", "Job latency", "ms"}, {10.0, 1.0, 5.0});
    assert(calls && active && latency);
    calls->Add();
    calls->Add(4);
    assert(calls->Value() == 5);
    assert(active->Set(2.5));
    assert(active->Add(0.5));
    assert(active->Value() == 3.0);
    assert(!active->Set(std::numeric_limits<double>::infinity()));
    assert(latency->Record(0.5));
    assert(latency->Record(3.0));
    assert(latency->Record(8.0));
    assert(latency->Record(12.0));
    const auto histogram = latency->Snapshot();
    assert(histogram.count == 4);
    assert(histogram.sum == 23.5);
    assert(histogram.min == 0.5 && histogram.max == 12.0);
    assert(latency->Quantile(0.5).value() == 5.0);
    assert(!latency->Quantile(0.9).has_value());
    assert(registry.Size() == 3);
    assert(!registry.GetOrCreateCounter({"gplatform.extra", "", "count"}));
    assert(!registry.GetOrCreateGauge({"gplatform.jobs.completed", "", "count"}));
    auto escapedSpan = tracer.StartSpan("canonical\"trace\nspan");
    assert(tracer.EndSpan(escapedSpan));
    ChromeTraceExporter canonicalExporter;
    std::string canonicalJson;
    std::string exportError;
    assert(canonicalExporter.Export(tracer.Snapshot(), canonicalJson, exportError));
    assert(exportError.empty());
    assert(canonicalJson.find("\"traceEvents\"") != std::string::npos);
    assert(canonicalJson.find("\\\"") != std::string::npos);
    assert(canonicalJson.find("\\n") != std::string::npos);
    auto activeSpan = tracer.StartSpan("still-active");
    const std::vector<Span> activeSnapshot{*activeSpan};
    assert(!canonicalExporter.Export(activeSnapshot, canonicalJson, exportError));
    assert(canonicalJson.empty());
    assert(!exportError.empty());
    assert(tracer.EndSpan(activeSpan));


    GPlatform::Core::JobSystem jobs;
    assert(jobs.Start(1));
    TraceContext submittedContext;
    std::future<TraceContext> jobFuture;
    {
        SpanScope submitScope(tracer, "job-submit");
        submittedContext = submitScope.Context();
        jobFuture = Adapters::SubmitWithTraceContext(jobs, [] { return CurrentTraceContext(); });
    }
    const auto jobContext = jobFuture.get();
    assert(jobContext.traceId.value == submittedContext.traceId.value);
    assert(jobContext.spanId == submittedContext.spanId);
    const auto cleanWorkerContext = jobs.Submit([] { return CurrentTraceContext(); }).get();
    assert(!cleanWorkerContext.Valid());
    const auto shutdownReport = jobs.Shutdown();
    assert(shutdownReport.completed);

    GPlatform::Events::EventBus eventBus;
    eventBus.Middleware().Add(Adapters::MakeEventBusTraceMiddleware());
    std::promise<TraceContext> eventPromise;
    auto eventFuture = eventPromise.get_future();
    auto eventSubscription = eventBus.Subscribe<DiagnosticsTestEvent>(
        [&eventPromise](const DiagnosticsTestEvent&) {
            eventPromise.set_value(CurrentTraceContext());
        });
    GPlatform::Events::EventContext envelope;
    TraceContext publishedContext;
    {
        SpanScope publishScope(tracer, "event-publish");
        publishedContext = publishScope.Context();
        Adapters::AttachTraceContext(envelope, publishedContext);
    }
    const auto queuedEvent = eventBus.PublishAsync(DiagnosticsTestEvent{7}, envelope);
    assert(queuedEvent.status == GPlatform::Events::EventStatus::Delivered);
    const auto deliveredContext = eventFuture.get();
    assert(deliveredContext.traceId.value == publishedContext.traceId.value);
    assert(deliveredContext.spanId == publishedContext.spanId);
    std::promise<bool> noTracePromise;
    auto noTraceFuture = noTracePromise.get_future();
    auto noTraceSubscription = eventBus.Subscribe<DiagnosticsTestNoTraceEvent>(
        [&noTracePromise](const DiagnosticsTestNoTraceEvent&) {
            noTracePromise.set_value(!CurrentTraceContext().Valid());
        });
    (void)eventBus.PublishAsync(DiagnosticsTestNoTraceEvent{});
    assert(noTraceFuture.get());
    eventBus.Shutdown(true);
    (void)eventSubscription;
    (void)noTraceSubscription;

    Engine::MemoryManager memoryManager(1024 * 1024);
    assert(memoryManager.set_category_limit("diagnostics-test", 4096));
    void* allocation = memoryManager.allocate("diagnostics-test", 128);
    assert(allocation != nullptr);
    MetricRegistry memoryRegistry;
    Adapters::MemoryMetricsAdapter memoryMetrics(memoryRegistry);
    assert(memoryMetrics.Valid());
    assert(memoryMetrics.Refresh(memoryManager));
    auto liveBytes = memoryRegistry.GetOrCreateGauge(
        {"gplatform.memory.global.used_bytes", "Live governed bytes", "bytes"});
    auto reservationCount = memoryRegistry.GetOrCreateCounter(
        {"gplatform.memory.reservations", "Successful resource reservations", "count"});
    assert(liveBytes && liveBytes->Value() >= 128.0);
    assert(reservationCount && reservationCount->Value() == 1);
    memoryManager.deallocate(allocation);
    assert(memoryMetrics.Refresh(memoryManager));
    assert(liveBytes->Value() == 0.0);
    return 0;
}
