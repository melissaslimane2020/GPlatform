#include "GPlatform/Diagnostics/Telemetry/Telemetry.hpp"
#include "GPlatform/Diagnostics/Sampling/Sampling.hpp"
#include "GPlatform/Diagnostics/Aggregation/Aggregation.hpp"
#include "GPlatform/Diagnostics/Alerts/Alerts.hpp"
#include <cassert>
#include <cmath>
using namespace GPlatform::Diagnostics;
int main() {
    TelemetryRecorder telemetry(2);
    assert(telemetry.Record("scene.frame"));
    assert(telemetry.Record("scene.entity", {{"count", std::int64_t{12}}}));
    assert(telemetry.Record("scene.frame"));
    auto events = telemetry.Snapshot();
    assert(events.events.size() == 2 && events.dropped == 1);
    assert(events.events.front().sequence == 2);
    assert(!telemetry.Record(""));
    assert(telemetry.Drain().size() == 2 && telemetry.Snapshot().events.empty());

    AlwaysOnSampler on; AlwaysOffSampler off;
    assert(on.ShouldSample("trace") && !off.ShouldSample("trace"));
    ProbabilitySampler half(0.5);
    assert(half.ShouldSample("stable-trace") == half.ShouldSample("stable-trace"));
    ParentBasedSampler parent(off);
    assert(parent.ShouldSample("child", true, true));
    assert(!parent.ShouldSample("root", true, false));

    RollingAggregator aggregate(3);
    assert(aggregate.Observe("frame.ms", 10));
    assert(aggregate.Observe("frame.ms", 20));
    assert(aggregate.Observe("frame.ms", 30));
    assert(aggregate.Observe("frame.ms", 40));
    AggregateSnapshot snapshot;
    assert(aggregate.Snapshot("frame.ms", snapshot));
    assert(snapshot.count == 4 && snapshot.mean == 25 && snapshot.minimum == 10 && snapshot.maximum == 40);
    assert(snapshot.p50 == 30 && snapshot.p95 == 40 && snapshot.p99 == 40);
    assert(!aggregate.Observe("frame.ms", std::nan("")));

    AlertEngine alerts;
    AlertRule rule{"frame-budget", "frame.ms", AlertComparison::Greater, 16.0, 14.0, 2,
                   std::chrono::milliseconds(0), DiagnosticSeverity::Warning};
    assert(alerts.AddRule(rule));
    MetricSnapshot metrics; metrics.values["frame.ms"] = 20.0;
    assert(alerts.Evaluate(metrics).empty());
    auto raised = alerts.Evaluate(metrics);
    assert(raised.size() == 1 && raised.front().active);
    metrics.values["frame.ms"] = 12.0;
    auto cleared = alerts.Evaluate(metrics);
    assert(cleared.size() == 1 && !cleared.front().active);
    assert(alerts.RemoveRule("frame-budget"));
    return 0;
}
