#pragma once

#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"
#include "GPlatform/Events/EventMiddleware.hpp"

namespace GPlatform::Diagnostics::Adapters {

inline void AttachTraceContext(GPlatform::Events::EventContext& event,
    const TraceContext& trace) {
    if (!trace.Valid()) return;
    event.traceIdHex = trace.traceId.value;
    event.spanId = trace.spanId;
    event.parentSpanId = trace.parentSpanId;
    event.traceFlags = trace.flags;
}

[[nodiscard]] inline TraceContext ReadTraceContext(
    const GPlatform::Events::EventContext& event) {
    TraceContext trace;
    trace.traceId.value = event.traceIdHex;
    trace.spanId = event.spanId;
    trace.parentSpanId = event.parentSpanId;
    trace.flags = event.traceFlags;
    return trace;
}

// Install this middleware once on EventBus::Middleware(). PublishAsync copies
// EventContext into its queued closure, so the same trace is restored on the
// worker while listeners and downstream middleware execute.
[[nodiscard]] inline GPlatform::Events::EventMiddleware MakeEventBusTraceMiddleware() {
    return [](const GPlatform::Events::EventContext& event,
        const GPlatform::Events::EventNext& next) {
        const auto trace = ReadTraceContext(event);
        if (!trace.Valid()) return next();
        ContextScope restore(trace);
        return next();
    };
}

} // namespace GPlatform::Diagnostics::Adapters
