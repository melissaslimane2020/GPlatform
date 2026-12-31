#include <GPlatform/CoreEngineRuntime/Engine.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <vector>

namespace
{
struct Probe
{
    std::vector<std::string>* events{};
};

GPlatform::Foundation::FoundationServiceLifecycle<Probe> MakeLifecycle()
{
    using namespace GPlatform;
    Foundation::FoundationServiceLifecycle<Probe> lifecycle;
    lifecycle.initialize = [](Probe& service)
    {
        service.events->push_back("initialize");
        return Subsystems::Result<void>::Success();
    };
    lifecycle.start = [](Probe& service)
    {
        service.events->push_back("start");
        return Subsystems::Result<void>::Success();
    };
    lifecycle.stop = [](Probe& service)
    {
        service.events->push_back("stop");
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::Busy,
            "injected stop failure",
            "stop-failing-service"
        });
    };
    lifecycle.shutdown = [](Probe& service)
    {
        service.events->push_back("shutdown");
        return Subsystems::Result<void>::Success();
    };
    return lifecycle;
}

void shutdownFailureIsVisibleInHealthSnapshot()
{
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto service = std::make_shared<Probe>(Probe{&events});
    auto lifecycle = MakeLifecycle();
    lifecycle.shutdown = [](Probe& value)
    {
        value.events->push_back("shutdown");
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::CallbackFailed,
            "injected shutdown failure",
            "shutdown-failing-service"
        });
    };

    const auto registered = runtime.RegisterService(
        Subsystems::SubsystemId{"shutdown-failing-service"},
        service,
        std::move(lifecycle));
    assert(registered);
    assert(runtime.Initialize("desktop"));

    const auto shutdown = runtime.Shutdown();
    assert(!shutdown);
    assert(shutdown.Error().code == Subsystems::ErrorCode::CallbackFailed);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);

    const auto snapshot = runtime.CaptureSnapshot();
    assert(snapshot.state == CoreEngineRuntime::RuntimeState::Failed);
    assert(snapshot.health.state == FoundationHealth::HealthState::Unhealthy);
    assert((events == std::vector<std::string>{"initialize", "shutdown"}));
}

void stopFailureIsSurfacedAsTerminalRuntimeFailure()
{
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto service = std::make_shared<Probe>(Probe{&events});

    const auto registered = runtime.RegisterService(
        Subsystems::SubsystemId{"stop-failing-service"},
        service,
        MakeLifecycle());
    assert(registered);

    const auto initialized = runtime.Initialize("desktop");
    assert(initialized);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Initialized);

    const auto started = runtime.Start();
    assert(started);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Running);

    const auto stopped = runtime.Stop();
    assert(!stopped);
    assert(stopped.Error().code == Subsystems::ErrorCode::Busy);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);

    // A failed pause must not be reported as a successful resume.
    const auto restarted = runtime.Start();
    assert(!restarted);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);

    // Shutdown remains available as the terminal cleanup path after Stop fails.
    const auto shutdown = runtime.Shutdown();
    assert(shutdown);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Stopped);
    assert((events == std::vector<std::string>{
        "initialize", "start", "stop", "shutdown"}));
}
} // namespace

int main()
{
    stopFailureIsSurfacedAsTerminalRuntimeFailure();
    shutdownFailureIsVisibleInHealthSnapshot();
}
