#include <GPlatform/Foundation/FoundationComposition.hpp>
namespace GPlatform::Foundation {
FoundationComposition::FoundationComposition() : orchestrator_(registry_) {}
FoundationComposition::~FoundationComposition() noexcept {
    try { (void)Shutdown(); } catch (...) {}
}
Subsystems::Result<void> FoundationComposition::Register(Subsystems::SubsystemDescriptor descriptor) {
    std::lock_guard lock(registration_mutex_);
    if (initialization_attempted_) return Subsystems::Result<void>::Failure({
        Subsystems::ErrorCode::InvalidState,
        "Foundation services cannot be registered after initialization has been attempted",
        descriptor.id.value
    });
    return registry_.Register(std::move(descriptor));
}
Subsystems::Result<Subsystems::DependencyPlan> FoundationComposition::Initialize(
    std::string_view platform, const std::set<std::string>& capabilities) {
    {
        std::lock_guard lock(registration_mutex_);
        if (initialization_attempted_) return Subsystems::Result<Subsystems::DependencyPlan>::Failure({
            Subsystems::ErrorCode::InvalidState,
            "FoundationComposition initialization is a one-shot operation",
            "FoundationComposition"
        });
        initialization_attempted_ = true;
    }
    return orchestrator_.Initialize(platform, capabilities);
}
Subsystems::Result<void> FoundationComposition::Start() { return orchestrator_.Start(); }
Subsystems::Result<void> FoundationComposition::Stop() { return orchestrator_.Stop(); }
Subsystems::Result<void> FoundationComposition::Shutdown() { return orchestrator_.Shutdown(); }
Subsystems::Result<void> FoundationComposition::Recover(const Subsystems::SubsystemId& id) { return orchestrator_.Recover(id); }
Subsystems::LifecycleState FoundationComposition::State(const Subsystems::SubsystemId& id) const { return orchestrator_.State(id); }
std::vector<Subsystems::SubsystemSnapshot> FoundationComposition::Snapshot() const { return orchestrator_.Snapshot(); }
Subsystems::ObserverSubscription FoundationComposition::Subscribe(Subsystems::SubsystemObserverCallbacks callbacks) {
    return orchestrator_.Subscribe(std::move(callbacks));
}
const Subsystems::SubsystemDiagnostics& FoundationComposition::Diagnostics() const noexcept { return orchestrator_.Diagnostics(); }
const Subsystems::SubsystemMetrics& FoundationComposition::Metrics() const noexcept { return orchestrator_.Metrics(); }
}
