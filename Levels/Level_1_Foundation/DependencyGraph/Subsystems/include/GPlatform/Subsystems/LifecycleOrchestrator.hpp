#pragma once
#include "DependencyResolver.hpp"
#include "Diagnostics.hpp"
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>
#include <vector>
namespace GPlatform::Subsystems {
class LifecycleOrchestrator {
 SubsystemRegistry& registry_;mutable std::mutex mutex_;DependencyPlan plan_;std::map<SubsystemId,LifecycleState> states_;
 std::shared_ptr<ObserverSubscriptionState> observers_{std::make_shared<ObserverSubscriptionState>()};std::vector<std::function<void()>> pending_notifications_;
 SubsystemDiagnostics diagnostics_;SubsystemMetrics metrics_;bool initialized_{},running_{},registry_lease_{};
 void ChangeState(const SubsystemId&,LifecycleState);void QueueFailure(const SubsystemFailure&);void DispatchNotifications();
public:
 explicit LifecycleOrchestrator(SubsystemRegistry& registry):registry_(registry){}
 ~LifecycleOrchestrator()noexcept;
 Result<DependencyPlan> Initialize(std::string_view platform={},const std::set<std::string>& capabilities={});
 Result<void> Start();Result<void> Stop();Result<void> Shutdown();Result<void> Recover(const SubsystemId&);
 LifecycleState State(const SubsystemId&)const;std::vector<SubsystemSnapshot> Snapshot()const;
 const SubsystemDiagnostics& Diagnostics()const{return diagnostics_;}const SubsystemMetrics& Metrics()const{return metrics_;}
 ObserverSubscription Subscribe(SubsystemObserverCallbacks);
};
}
