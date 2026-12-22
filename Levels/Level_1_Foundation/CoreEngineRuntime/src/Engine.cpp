#include <GPlatform/CoreEngineRuntime/Engine.hpp>

#include <utility>

namespace GPlatform::CoreEngineRuntime {

Engine::Engine() {
    (void)health_.Register({
        "foundation.runtime.lifecycle",
        "FoundationRuntime",
        true,
        [this] { return EvaluateLifecycle(State()); }
    });
}

Engine::~Engine() noexcept {
    try {
        (void)Shutdown();
    } catch (...) {
        state_.store(RuntimeState::Failed, std::memory_order_release);
    }
}

Subsystems::Result<void> Engine::Register(Subsystems::SubsystemDescriptor descriptor) {
    std::lock_guard lock(operation_mutex_);
    if (State() != RuntimeState::Created) {
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::InvalidState,
            "Runtime services can only be registered before initialization",
            descriptor.id.value
        });
    }
    return composition_.Register(std::move(descriptor));
}

Subsystems::Result<Subsystems::DependencyPlan> Engine::Initialize(
    std::string_view platform, const std::set<std::string>& capabilities) {
    std::lock_guard lock(operation_mutex_);
    if (State() != RuntimeState::Created) {
        return Subsystems::Result<Subsystems::DependencyPlan>::Failure({
            Subsystems::ErrorCode::InvalidState,
            "Runtime initialization is a one-shot operation",
            "CoreEngineRuntime"
        });
    }

    state_.store(RuntimeState::Initializing, std::memory_order_release);
    auto result = composition_.Initialize(platform, capabilities);
    state_.store(result ? RuntimeState::Initialized : RuntimeState::Failed,
                 std::memory_order_release);
    return result;
}

Subsystems::Result<void> Engine::Start() {
    std::lock_guard lock(operation_mutex_);
    const auto current = State();
    if (current != RuntimeState::Initialized && current != RuntimeState::Paused) {
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::InvalidState,
            "Runtime can only start after initialization or a completed pause",
            "CoreEngineRuntime"
        });
    }

    auto result = composition_.Start();
    state_.store(result ? RuntimeState::Running : RuntimeState::Failed,
                 std::memory_order_release);
    return result;
}

Subsystems::Result<void> Engine::Stop() {
    std::lock_guard lock(operation_mutex_);
    if (State() != RuntimeState::Running) {
        return Subsystems::Result<void>::Failure({
            Subsystems::ErrorCode::InvalidState,
            "Only a running runtime can be paused",
            "CoreEngineRuntime"
        });
    }

    auto result = composition_.Stop();
    state_.store(result ? RuntimeState::Paused : RuntimeState::Failed,
                 std::memory_order_release);
    return result;
}

Subsystems::Result<void> Engine::Shutdown() {
    std::lock_guard lock(operation_mutex_);
    const auto current = State();
    if (current == RuntimeState::Stopped) {
        return Subsystems::Result<void>::Success();
    }

    state_.store(RuntimeState::ShuttingDown, std::memory_order_release);
    auto result = composition_.Shutdown();
    state_.store(result ? RuntimeState::Stopped : RuntimeState::Failed,
                 std::memory_order_release);
    return result;
}

RuntimeSnapshot Engine::CaptureSnapshot() const {
    RuntimeSnapshot snapshot;
    snapshot.state = State();
    snapshot.services = composition_.Snapshot();
    snapshot.health = health_.Evaluate();
    return snapshot;
}

FoundationHealth::HealthReport Engine::EvaluateHealth() const {
    return health_.Evaluate();
}

const Subsystems::SubsystemDiagnostics& Engine::Diagnostics() const noexcept {
    return composition_.Diagnostics();
}

const Subsystems::SubsystemMetrics& Engine::Metrics() const noexcept {
    return composition_.Metrics();
}

FoundationHealth::HealthCheckResult Engine::EvaluateLifecycle(RuntimeState state) {
    using FoundationHealth::HealthState;
    switch (state) {
        case RuntimeState::Initialized:
        case RuntimeState::Running:
            return {HealthState::Healthy, "Foundation runtime is operational"};
        case RuntimeState::Paused:
            return {HealthState::Degraded, "Foundation runtime is paused"};
        case RuntimeState::Created:
            return {HealthState::Unknown, "Foundation runtime has not been initialized"};
        case RuntimeState::Initializing:
            return {HealthState::Unknown, "Foundation runtime initialization is in progress"};
        case RuntimeState::ShuttingDown:
            return {HealthState::Degraded, "Foundation runtime is shutting down"};
        case RuntimeState::Stopped:
            return {HealthState::Unknown, "Foundation runtime is stopped"};
        case RuntimeState::Failed:
            return {HealthState::Unhealthy, "Foundation runtime lifecycle failed"};
    }
    return {HealthState::Unhealthy, "Foundation runtime entered an invalid state"};
}

} // namespace GPlatform::CoreEngineRuntime
