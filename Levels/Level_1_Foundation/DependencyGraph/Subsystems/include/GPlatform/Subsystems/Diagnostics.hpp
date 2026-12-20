#pragma once
#include "Registry.hpp"
namespace GPlatform::Subsystems {
struct SubsystemObserverCallbacks {
 std::function<void(const SubsystemId&,LifecycleState,LifecycleState)> state_changed;
 std::function<void(const SubsystemFailure&)> failure;
};
struct ObserverSubscriptionState {
 mutable std::mutex mutex;
 std::map<std::uint64_t,SubsystemObserverCallbacks> callbacks;
 std::uint64_t next_id{1};
};
class ObserverSubscription {
 std::weak_ptr<ObserverSubscriptionState> state_;
 std::uint64_t id_{};
 ObserverSubscription(std::weak_ptr<ObserverSubscriptionState> s,std::uint64_t id):state_(std::move(s)),id_(id){}
 friend class LifecycleOrchestrator;
public:
 ObserverSubscription()=default;
 ObserverSubscription(const ObserverSubscription&)=delete;
 ObserverSubscription& operator=(const ObserverSubscription&)=delete;
 ObserverSubscription(ObserverSubscription&& other) noexcept:state_(std::move(other.state_)),id_(std::exchange(other.id_,0)){}
 ObserverSubscription& operator=(ObserverSubscription&& other) noexcept {if(this!=&other){Reset();state_=std::move(other.state_);id_=std::exchange(other.id_,0);}return *this;}
 ~ObserverSubscription(){Reset();}
 void Reset() noexcept {if(!id_)return;if(auto s=state_.lock()){std::lock_guard lock(s->mutex);s->callbacks.erase(id_);}id_=0;state_.reset();}
 explicit operator bool()const noexcept{return id_!=0&&!state_.expired();}
};
class SubsystemDiagnostics{mutable std::mutex mutex_;std::vector<SubsystemFailure>failures_;std::uint64_t sequence_{};public:void Record(const SubsystemId&,const SubsystemError&);std::vector<SubsystemFailure>Failures()const;void Clear();};
class SubsystemMetrics{mutable std::mutex mutex_;std::map<SubsystemId,SubsystemMetric>metrics_;public:void Add(const SubsystemId&,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,std::chrono::nanoseconds,bool);std::vector<SubsystemMetric>Snapshot()const;};
class SubsystemSnapshotStore{public:static std::vector<SubsystemSnapshot>Capture(const SubsystemRegistry&,const std::map<SubsystemId,LifecycleState>&);};
class StartupTransaction{std::vector<SubsystemId>done_;public:void Commit(const SubsystemId&i){done_.push_back(i);}const auto&Completed()const{return done_;}};
class RollbackManager{public:static std::vector<SubsystemError> Rollback(const SubsystemRegistry&,const StartupTransaction&);};
class ShutdownCoordinator{public:static std::vector<SubsystemError> Shutdown(const SubsystemRegistry&,const std::vector<SubsystemId>&,std::map<SubsystemId,LifecycleState>&);};
class SubsystemRecovery{public:static Result<void>Quarantine(const SubsystemId&,std::map<SubsystemId,LifecycleState>&);static Result<void>Reset(const SubsystemId&,std::map<SubsystemId,LifecycleState>&);};
}