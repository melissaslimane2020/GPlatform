#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <utility>
namespace GPlatform::Events {
class EventSubscription final{
public:
 EventSubscription()=default;
 EventSubscription(std::shared_ptr<std::atomic_bool>a,std::shared_ptr<std::recursive_mutex>g):active_(std::move(a)),gate_(std::move(g)){}
 EventSubscription(const EventSubscription&)=delete;EventSubscription&operator=(const EventSubscription&)=delete;
 EventSubscription(EventSubscription&&)=default;
 EventSubscription&operator=(EventSubscription&&x)noexcept{if(this!=&x){Reset();active_=std::move(x.active_);gate_=std::move(x.gate_);}return *this;}
 ~EventSubscription(){Reset();}
 void Reset()noexcept{if(active_){if(gate_){std::scoped_lock l(*gate_);active_->store(false,std::memory_order_release);}else active_->store(false,std::memory_order_release);}active_.reset();gate_.reset();}
 bool IsActive()const noexcept{return active_&&active_->load(std::memory_order_acquire);}
private:std::shared_ptr<std::atomic_bool>active_;std::shared_ptr<std::recursive_mutex>gate_;
};
}
