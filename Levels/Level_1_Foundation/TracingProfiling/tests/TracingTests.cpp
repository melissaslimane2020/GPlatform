#include "GPlatform/Diagnostics/Tracing/TraceContext.hpp"
#include "GPlatform/Diagnostics/Tracing/SpanScope.hpp"
#include "GPlatform/Diagnostics/Tracing/Tracer.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

namespace
{
    using namespace GPlatform::Diagnostics;

    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            std::fprintf(stderr, "%s\n", message);
            std::abort();
        }
    }
}

int main()
{
    using namespace GPlatform::Diagnostics;

    Tracer tracer(32);
    Require(!CurrentTraceContext().Valid(),
        "Trace context unexpectedly leaked into the test thread.");

    TraceContext root;
    {
        SpanScope rootScope(tracer, "asset-import");
        root = rootScope.Context();
        Require(root.Valid(), "Root span context is invalid.");
        Require(root.parentSpanId.empty(), "Root span unexpectedly has a parent.");

        {
            SpanScope childScope(tracer, "mesh-decode");
            const auto child = CurrentTraceContext();
            Require(child.Valid(), "Child span context is invalid.");
            Require(child.traceId.value == root.traceId.value,
                "Child span did not retain the root trace ID.");
            Require(child.parentSpanId == root.spanId,
                "Child span did not reference the root span.");
            Require(child.spanId != root.spanId,
                "Child span reused the root span ID.");
        }

        Require(CurrentTraceContext().spanId == root.spanId,
            "Destroying the child span did not restore its parent context.");
    }

    Require(!CurrentTraceContext().Valid(),
        "Destroying the root span did not restore the previous context.");
    const auto completed = tracer.Snapshot();
    Require(completed.size() == 2, "Tracer did not retain both completed spans.");
    Require(completed[0].IsEnded() && completed[1].IsEnded(),
        "Tracer retained a span that was not ended.");

    const auto token = CaptureTraceContext();
    Require(!token.Valid(), "Empty context capture unexpectedly became valid.");
    std::atomic<bool> propagated{ false };
    {
        SpanScope scope(tracer, "worker-propagation");
        const auto captured = CaptureTraceContext();
        std::thread worker([captured, &propagated]
        {
            ContextScope context(captured);
            propagated.store(CurrentTraceContext().Valid(), std::memory_order_release);
        });
        worker.join();
        Require(CurrentTraceContext().spanId == scope.Context().spanId,
            "Worker context installation changed the producer thread context.");
    }
    Require(propagated.load(std::memory_order_acquire),
        "Captured trace context was not installed on the worker thread.");
    Require(!CurrentTraceContext().Valid(),
        "Worker propagation leaked context into the producer thread.");

    std::function<TraceContext()> bound;
    {
        SpanScope scope(tracer, "bound-callable");
        bound = BindTraceContext([] { return CurrentTraceContext(); });
    }
    const auto rebound = bound();
    Require(rebound.Valid(), "BindTraceContext did not restore the captured context.");
    Require(!CurrentTraceContext().Valid(),
        "Bound callable leaked its context after returning.");

    Tracer bounded(2);
    for (int index = 0; index < 5; ++index)
    {
        auto span = bounded.StartSpan("bounded-span");
        Require(bounded.EndSpan(span), "Could not end a bounded test span.");
    }
    Require(bounded.Snapshot().size() == 2,
        "Tracer did not enforce its configured capacity.");
    Require(bounded.DroppedSpans() == 3,
        "Tracer dropped-span counter is incorrect.");

    return 0;
}
