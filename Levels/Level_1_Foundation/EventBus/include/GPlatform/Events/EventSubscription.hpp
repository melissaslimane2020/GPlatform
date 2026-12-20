#pragma once
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <utility>
namespace GPlatform::Events {
class EventSubscription final {
public:
 EventSubscription()=default;
 EventSubscription(std::shared_ptr<std::atomic_bool>activeState,std::function<void(bool)>setActive,
                   std::function<void(bool)>setPaused,std::function<bool(std::chrono::milliseconds)>waitIdle)
  :activeState_(std::move(activeState)),setActive_(std::move(setActive)),setPaused_(std::move(setPaused)),waitIdle_(std::move(waitIdle)){}
 EventSubscription(const EventSubscription&)=delete;EventSubscription&operator=(const EventSubscription&)=delete;
 EventSubscription(EventSubscription&&other)noexcept{MoveFrom(std::move(other));}
 EventSubscription&operator=(EventSubscription&&other)noexcept{if(this!=&other){Reset();MoveFrom(std::move(other));}return *this;}
 ~EventSubscription(){Reset();}
 void Reset()noexcept{if(activeState_&&setActive_){try{setActive_(false);}catch(...){}}activeState_.reset();setActive_={};setPaused_={};waitIdle_={};}
 bool ResetAndWait(std::chrono::milliseconds timeout=std::chrono::milliseconds::max())noexcept{
  if(timeout.count()<0)return false;std::function<bool(std::chrono::milliseconds)>wait;
  try{wait=waitIdle_;}catch(...){Reset();return false;}Reset();if(!wait)return true;try{return wait(timeout);}catch(...){return false;}
 }
 bool Pause()noexcept{if(!IsActive()||!setPaused_)return false;try{setPaused_(true);return true;}catch(...){return false;}}
 bool Resume()noexcept{if(!IsActive()||!setPaused_)return false;try{setPaused_(false);return true;}catch(...){return false;}}
 bool WaitForIdle(std::chrono::milliseconds timeout=std::chrono::milliseconds::max())const noexcept{
  if(timeout.count()<0)return false;if(!waitIdle_)return true;try{return waitIdle_(timeout);}catch(...){return false;}
 }
 [[nodiscard]]bool IsActive()const noexcept{return activeState_&&activeState_->load(std::memory_order_acquire);}
private:
 void MoveFrom(EventSubscription&&o)noexcept{activeState_=std::move(o.activeState_);setActive_=std::move(o.setActive_);setPaused_=std::move(o.setPaused_);waitIdle_=std::move(o.waitIdle_);}
 std::shared_ptr<std::atomic_bool>activeState_;std::function<void(bool)>setActive_,setPaused_;std::function<bool(std::chrono::milliseconds)>waitIdle_;
};
} // namespace GPlatform::Events
