#pragma once
#include "LifecycleState.hpp"
#include "SubsystemFailure.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
namespace GPlatform::Subsystems {
class LifecycleOrchestrator;
struct SubsystemObserverCallbacks { std::function<void(const SubsystemId&,LifecycleState,LifecycleState)> state_changed;std::function<void(const SubsystemFailure&)> failure; };
struct ObserverSubscriptionState { mutable std::mutex mutex;std::map<std::uint64_t,SubsystemObserverCallbacks> callbacks;std::uint64_t next_id{1}; };
class ObserverSubscription { std::weak_ptr<ObserverSubscriptionState> state_;std::uint64_t id_{};ObserverSubscription(std::weak_ptr<ObserverSubscriptionState> s,std::uint64_t id):state_(std::move(s)),id_(id){}friend class LifecycleOrchestrator;
public:ObserverSubscription()=default;ObserverSubscription(const ObserverSubscription&)=delete;ObserverSubscription& operator=(const ObserverSubscription&)=delete;ObserverSubscription(ObserverSubscription&& other)noexcept:state_(std::move(other.state_)),id_(std::exchange(other.id_,0)){}ObserverSubscription& operator=(ObserverSubscription&& other)noexcept{if(this!=&other){Reset();state_=std::move(other.state_);id_=std::exchange(other.id_,0);}return *this;}~ObserverSubscription(){Reset();}void Reset()noexcept{if(!id_)return;if(auto s=state_.lock()){std::lock_guard lock(s->mutex);s->callbacks.erase(id_);}id_=0;state_.reset();}explicit operator bool()const noexcept{return id_!=0&&!state_.expired();}
};
}