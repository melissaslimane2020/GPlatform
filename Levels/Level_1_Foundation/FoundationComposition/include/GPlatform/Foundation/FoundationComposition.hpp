#pragma once
#include <GPlatform/Foundation/FoundationServiceLifecycle.hpp>
#include <GPlatform/Subsystems/Subsystems.hpp>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Foundation {
class FoundationComposition final {
public:
    FoundationComposition();
    FoundationComposition(const FoundationComposition&) = delete;
    FoundationComposition& operator=(const FoundationComposition&) = delete;
    FoundationComposition(FoundationComposition&&) = delete;
    FoundationComposition& operator=(FoundationComposition&&) = delete;
    ~FoundationComposition() noexcept;

    [[nodiscard]] Subsystems::Result<void> Register(Subsystems::SubsystemDescriptor descriptor);

    template<class Service>
    [[nodiscard]] Subsystems::Result<void> RegisterService(
        Subsystems::SubsystemId id, std::shared_ptr<Service> service,
        FoundationServiceLifecycle<Service> lifecycle,
        Subsystems::SubsystemVersion version = {},
        std::vector<Subsystems::SubsystemDependency> dependencies = {},
        std::string description = {},
        Subsystems::SubsystemPlatformConstraints platform = {}) {
        if (!service || !lifecycle.initialize || !lifecycle.shutdown) {
            return Subsystems::Result<void>::Failure({
                Subsystems::ErrorCode::InvalidArgument,
                "RegisterService requires a live service, initialize callback and shutdown callback",
                id.value
            });
        }
        Subsystems::SubsystemDescriptor descriptor;
        descriptor.id = std::move(id);
        descriptor.version = version;
        descriptor.description = std::move(description);
        descriptor.platform = std::move(platform);
        descriptor.dependencies = std::move(dependencies);
        descriptor.lifecycle.initialize = [service, fn = std::move(lifecycle.initialize)] {
            return fn(*service);
        };
        if (lifecycle.start) descriptor.lifecycle.start = [service, fn = std::move(lifecycle.start)] {
            return fn(*service);
        };
        if (lifecycle.stop) descriptor.lifecycle.stop_result = [service, fn = std::move(lifecycle.stop)] {
            return fn(*service);
        };
        descriptor.lifecycle.shutdown_result = [service, fn = std::move(lifecycle.shutdown)] {
            return fn(*service);
        };
        return Register(std::move(descriptor));
    }

    [[nodiscard]] Subsystems::Result<Subsystems::DependencyPlan> Initialize(
        std::string_view platform = {}, const std::set<std::string>& capabilities = {});
    [[nodiscard]] Subsystems::Result<void> Start();
    [[nodiscard]] Subsystems::Result<void> Stop();
    [[nodiscard]] Subsystems::Result<void> Shutdown();
    [[nodiscard]] Subsystems::Result<void> Recover(const Subsystems::SubsystemId& id);
    [[nodiscard]] Subsystems::LifecycleState State(const Subsystems::SubsystemId& id) const;
    [[nodiscard]] std::vector<Subsystems::SubsystemSnapshot> Snapshot() const;
    [[nodiscard]] Subsystems::ObserverSubscription Subscribe(Subsystems::SubsystemObserverCallbacks callbacks);
    [[nodiscard]] const Subsystems::SubsystemDiagnostics& Diagnostics() const noexcept;
    [[nodiscard]] const Subsystems::SubsystemMetrics& Metrics() const noexcept;

private:
    Subsystems::SubsystemRegistry registry_;
    Subsystems::LifecycleOrchestrator orchestrator_;
    mutable std::mutex registration_mutex_;
    bool initialization_attempted_{false};
};
}
