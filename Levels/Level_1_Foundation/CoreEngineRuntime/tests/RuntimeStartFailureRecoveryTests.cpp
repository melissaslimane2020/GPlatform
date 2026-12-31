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
    std::string name;
};

GPlatform::Foundation::FoundationServiceLifecycle<Probe> MakeLifecycle(
    bool failStart = false)
{
    using namespace GPlatform;
    Foundation::FoundationServiceLifecycle<Probe> lifecycle;
    lifecycle.initialize = [](Probe& service)
    {
        service.events->push_back(service.name + ":initialize");
        return Subsystems::Result<void>::Success();
    };
    lifecycle.start = [failStart](Probe& service)
    {
        service.events->push_back(service.name + ":start");
        if (failStart)
        {
            return Subsystems::Result<void>::Failure({
                Subsystems::ErrorCode::CallbackFailed,
                "injected start failure",
                service.name
            });
        }
        return Subsystems::Result<void>::Success();
    };
    lifecycle.stop = [](Probe& service)
    {
        service.events->push_back(service.name + ":stop");
        return Subsystems::Result<void>::Success();
    };
    lifecycle.shutdown = [](Probe& service)
    {
        service.events->push_back(service.name + ":shutdown");
        return Subsystems::Result<void>::Success();
    };
    return lifecycle;
}

void failedStartRollsBackEarlierServices()
{
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto provider = std::make_shared<Probe>(Probe{&events, "provider"});
    auto consumer = std::make_shared<Probe>(Probe{&events, "consumer"});

    const auto providerRegistered = runtime.RegisterService(
        Subsystems::SubsystemId{"provider"}, provider, MakeLifecycle(), {1, 0, 0});
    assert(providerRegistered);

    const auto consumerRegistered = runtime.RegisterService(
        Subsystems::SubsystemId{"consumer"}, consumer, MakeLifecycle(true), {1, 0, 0},
        {{Subsystems::SubsystemId{"provider"}, Subsystems::DependencyKind::Required, {}, {}}});
    assert(consumerRegistered);

    const auto initialized = runtime.Initialize("desktop");
    assert(initialized);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Initialized);

    const auto started = runtime.Start();
    assert(!started);
    assert(started.Error().code == Subsystems::ErrorCode::CallbackFailed);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Failed);

    const auto providerState = runtime.Diagnostics().Snapshot();
    (void)providerState;
    const std::vector<std::string> expectedBeforeShutdown{
        "provider:initialize",
        "consumer:initialize",
        "provider:start",
        "consumer:start",
        "provider:stop"
    };
    assert(events == expectedBeforeShutdown);

    const auto shutdown = runtime.Shutdown();
    assert(shutdown);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Stopped);
    assert(events.size() == expectedBeforeShutdown.size() + 2);
    assert(events[5] == "consumer:shutdown");
    assert(events[6] == "provider:shutdown");
}

void failedStartPreventsRestartAndRegistration()
{
    using namespace GPlatform;
    CoreEngineRuntime::Engine runtime;
    std::vector<std::string> events;
    auto service = std::make_shared<Probe>(Probe{&events, "unstable"});

    const auto registered = runtime.RegisterService(
        Subsystems::SubsystemId{"unstable"}, service, MakeLifecycle(true));
    assert(registered);
    const auto initialized = runtime.Initialize("desktop");
    assert(initialized);
    const auto started = runtime.Start();
    assert(!started);

    const auto restarted = runtime.Start();
    assert(!restarted);
    const auto lateRegistration = runtime.RegisterService(
        Subsystems::SubsystemId{"late"},
        std::make_shared<Probe>(Probe{&events, "late"}),
        MakeLifecycle());
    assert(!lateRegistration);

    const auto shutdown = runtime.Shutdown();
    assert(shutdown);
    assert(runtime.State() == CoreEngineRuntime::RuntimeState::Stopped);
}
} // namespace

int main()
{
    failedStartRollsBackEarlierServices();
    failedStartPreventsRestartAndRegistration();
}
