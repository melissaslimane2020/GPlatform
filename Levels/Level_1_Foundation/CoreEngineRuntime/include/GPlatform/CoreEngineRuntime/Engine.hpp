#pragma once

#include <GPlatform/Foundation/FoundationComposition.hpp>
#include <GPlatform/FoundationHealth/HealthRegistry.hpp>

#include <atomic>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::CoreEngineRuntime {

enum class RuntimeState : unsigned char {
    Created,
    Initializing,
    Initialized,
    Running,
    Paused,
    ShuttingDown,
    Stopped,
    Failed
};

struct RuntimeSnapshot final {
    RuntimeState state{RuntimeState::Created};
    std::vector<Subsystems::SubsystemSnapshot> services;
    FoundationHealth::HealthReport health;
};

// Level 1 application/platform lifecycle host. Game simulation, frame scheduling,
// worlds and rendering remain owned by Level 6 and consume this runtime boundary.
class Engine final {
public:
    Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;
    ~Engine() noexcept;

    [[nodiscard]] Subsystems::Result<void> Register(
        Subsystems::SubsystemDescriptor descriptor);

    template<class Service>
    [[nodiscard]] Subsystems::Result<void> RegisterService(
        Subsystems::SubsystemId id,
        std::shared_ptr<Service> service,
        Foundation::FoundationServiceLifecycle<Service> lifecycle,
        Subsystems::SubsystemVersion version = {},
        std::vector<Subsystems::SubsystemDependency> dependencies = {},
        std::string description = {},
        Subsystems::SubsystemPlatformConstraints platform = {}) {
        std::lock_guard lock(operation_mutex_);
        if (state_.load(std::memory_order_acquire) != RuntimeState::Created) {
            return Subsystems::Result<void>::Failure({
                Subsystems::ErrorCode::InvalidState,
                "Runtime services can only be registered before initialization",
                id.value
            });
        }
        return composition_.RegisterService(
            std::move(id), std::move(service), std::move(lifecycle), version,
            std::move(dependencies), std::move(description), std::move(platform));
    }

    [[nodiscard]] Subsystems::Result<Subsystems::DependencyPlan> Initialize(
        std::string_view platform = {},
        const std::set<std::string>& capabilities = {});
    [[nodiscard]] Subsystems::Result<void> Start();
    // Stop pauses services in reverse dependency order; Start resumes them.
    [[nodiscard]] Subsystems::Result<void> Stop();
    // Shutdown is terminal and releases all registered service instances.
    [[nodiscard]] Subsystems::Result<void> Shutdown();

    [[nodiscard]] RuntimeState State() const noexcept {
        return state_.load(std::memory_order_acquire);
    }
    [[nodiscard]] RuntimeSnapshot CaptureSnapshot() const;
    [[nodiscard]] FoundationHealth::HealthReport EvaluateHealth() const;
    [[nodiscard]] const Subsystems::SubsystemDiagnostics& Diagnostics() const noexcept;
    [[nodiscard]] const Subsystems::SubsystemMetrics& Metrics() const noexcept;

private:
    static FoundationHealth::HealthCheckResult EvaluateLifecycle(RuntimeState state);

    mutable std::mutex operation_mutex_;
    std::atomic<RuntimeState> state_{RuntimeState::Created};
    Foundation::FoundationComposition composition_;
    FoundationHealth::HealthRegistry health_;
};

} // namespace GPlatform::CoreEngineRuntime
