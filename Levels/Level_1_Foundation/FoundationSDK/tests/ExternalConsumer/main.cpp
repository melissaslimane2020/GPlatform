#include <GPlatform/FoundationSDK/FoundationSDK.hpp>
#include <GPlatform/CoreEngineRuntime/Engine.hpp>
#include <GPlatform/FoundationHealth/HealthRegistry.hpp>
#include <GPlatform/Diagnostics/Diagnostics.hpp>
#include <cassert>

int main() {
    static_assert(GPlatform::FoundationSDK::VersionMajor == 1);
    assert(GPlatform::FoundationSDK::Version == "1.0.0");
    GPlatform::CoreEngineRuntime::Engine runtime;
    assert(runtime.State() == GPlatform::CoreEngineRuntime::RuntimeState::Created);
    assert(runtime.EvaluateHealth().checks.size() == 1);
    GPlatform::FoundationHealth::HealthRegistry health;
    assert(health.Evaluate().state == GPlatform::FoundationHealth::HealthState::Unknown);
    GPlatform::Diagnostics::MetricRegistry metrics;
    metrics.GetCounter("external.sdk.consumer")->Increment();
    assert(metrics.Snapshot().values.at("external.sdk.consumer") == 1.0);
}
