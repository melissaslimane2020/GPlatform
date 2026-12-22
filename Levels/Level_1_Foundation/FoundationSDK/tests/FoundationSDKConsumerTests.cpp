#include "GPlatform/FoundationSDK/FoundationSDK.hpp"
#include "GPlatform/FoundationHealth/HealthRegistry.hpp"
#include "GPlatform/Diagnostics/Diagnostics.hpp"
#include <cassert>
int main() {
    static_assert(GPlatform::FoundationSDK::VersionMajor == 1);
    assert(GPlatform::FoundationSDK::Name == "GPlatform Foundation SDK");
    GPlatform::FoundationHealth::HealthRegistry health;
    assert(health.Evaluate().state == GPlatform::FoundationHealth::HealthState::Unknown);
    GPlatform::Diagnostics::MetricRegistry metrics;
    metrics.GetCounter("sdk.consumer.compile")->Increment();
    assert(metrics.Snapshot().values.at("sdk.consumer.compile") == 1.0);
}
