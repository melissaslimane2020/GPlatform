#include <GPlatform/CoreEngineRuntime/Engine.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <vector>

namespace {
struct Probe {
    std::vector<std::string>* events{};
};

GPlatform::Foundation::FoundationServiceLifecycle<Probe> Lifecycle() {
    GPlatform::Foundation::FoundationServiceLifecycle<Probe> lifecycle;
    lifecycle.initialize = [](Probe& service) {
        service.events->push_back("initialize");
        return GPlatform::Subsystems::Result<void>::Success();
    };
    lifecycle.start = [](Probe& service) {
        service.events->push_back("start");
        return GPlatform::Subsystems::Result<void>::Success();
    };
    lifecycle.stop = [](Probe& service) {
        service.events->push_back("stop");
        return GPlatform::Subsystems::Result<void>::Success();
    };
    lifecycle.shutdown = [](Probe& service) {
        service.events->push_back("shutdown");
        return GPlatform::Subsystems::Result<void>::Success();
    };
    return lifecycle;
}

void lifecycleAndHealthAreIntegrated() {
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto service = std::make_shared<Probe>(Probe{&events});

    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Created);
    const auto before = runtime.EvaluateHealth();
    assert(before.checks.size() == 1);
    assert(before.checks.front().id == "foundation.runtime.lifecycle");

    assert(runtime.RegisterService(
        Subsystems::SubsystemId{"probe"}, service, Lifecycle(), {1, 0, 0}));
    const auto plan = runtime.Initialize("desktop");
    assert(plan);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Initialized);
    assert(plan.Value().startup_order.size() == 1);

    assert(runtime.Start());
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Running);
    assert(runtime.EvaluateHealth().state == FoundationHealth::HealthState::Healthy);

    assert(runtime.Stop());
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Paused);
    assert(runtime.EvaluateHealth().state == FoundationHealth::HealthState::Degraded);

    assert(runtime.Start());
    const auto snapshot = runtime.CaptureSnapshot();
    assert(snapshot.state == CoreEngineRuntime::RuntimeState::Running);
    assert(snapshot.services.size() == 1);
    assert(snapshot.health.state == FoundationHealth::HealthState::Healthy);

    assert(runtime.Shutdown());
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Stopped);
    assert(runtime.Shutdown());
    assert((events == std::vector<std::string>{
        "initialize", "start", "stop", "start", "stop", "shutdown"}));

    assert(!runtime.RegisterService(
        Subsystems::SubsystemId{"late"}, std::make_shared<Probe>(Probe{&events}), Lifecycle()));
    assert(!runtime.Start());
}

void initializationFailureIsVisibleAndTerminal() {
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    auto service = std::make_shared<Probe>();
    auto lifecycle = Lifecycle();
    lifecycle.initialize = [](Probe&) {
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::CallbackFailed,
            "injected initialization failure",
            "failing-service"
        });
    };
    assert(runtime.RegisterService(Subsystems::SubsystemId{"failing-service"}, service, std::move(lifecycle)));
    const auto result = runtime.Initialize("desktop");
    assert(!result);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);
    assert(runtime.EvaluateHealth().state == FoundationHealth::HealthState::Unhealthy);
    assert(!runtime.Start());
    assert(runtime.Shutdown());
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Stopped);
}

void dependencyFailureIsReportedBeforeCallbacksRun() {
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto service = std::make_shared<Probe>(Probe{&events});
    assert(runtime.RegisterService(
        Subsystems::SubsystemId{"consumer"}, service, Lifecycle(), {1, 0, 0},
        {{Subsystems::SubsystemId{"missing-provider"}, Subsystems::DependencyKind::Required, {}, {}}}));
    const auto result = runtime.Initialize("desktop");
    assert(!result);
    assert(result.Error().code == Subsystems::ErrorCode::MissingDependency);
    assert(events.empty());
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);
    assert(runtime.Shutdown());
}
} // namespace

int main() {
    lifecycleAndHealthAreIntegrated();
    initializationFailureIsVisibleAndTerminal();
    dependencyFailureIsReportedBeforeCallbacksRun();
}
