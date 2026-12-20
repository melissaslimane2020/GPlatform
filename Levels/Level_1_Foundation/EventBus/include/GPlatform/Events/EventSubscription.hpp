#pragma once
#include <chrono>
#include <functional>
#include <utility>
namespace GPlatform::Events {
class EventSubscription final {
public:
 EventSubscription()=default;
 EventSubscription(std::function<void(bool)>setActive,std::function<void(bool)>setPaused,
                   std::function<bool(std::chrono::milliseconds)>waitIdle,std::function<bool()>isActive)
  :setActive_(std::move(setActive)),setPaused_(std::move(setPaused)),waitIdle_(std::move(waitIdle)),isActive_(std::move(isActive)),active_(true){}
 EventSubscription(const EventSubscription&)=delete;EventSubscription&operator=(const EventSubscription&)=delete;
 EventSubscription(EventSubscription&&other)noexcept{MoveFrom(std::move(other));}
 EventSubscription&operator=(EventSubscription&&other)noexcept{if(this!=&other){Reset();MoveFrom(std::move(other));}return *this;}
 ~EventSubscription(){Reset();}
 void Reset()noexcept{if(active_&&setActive_){try{setActive_(false);}catch(...){}}active_=false;setActive_={};setPaused_={};waitIdle_={};isActive_={};}
 bool ResetAndWait(std::chrono::milliseconds timeout=std::chrono::milliseconds::max())noexcept{
  if(timeout.count()<0)return false;auto wait=waitIdle_;Reset();if(!wait)return true;try{return wait(timeout);}catch(...){return false;}
 }
 bool Pause()noexcept{if(!active_||!setPaused_)return false;try{setPaused_(true);return true;}catch(...){return false;}}
 bool Resume()noexcept{if(!active_||!setPaused_)return false;try{setPaused_(false);return true;}catch(...){return false;}}
 bool WaitForIdle(std::chrono::milliseconds timeout=std::chrono::milliseconds::max())const noexcept{
  if(timeout.count()<0)return false;if(!waitIdle_)return true;try{return waitIdle_(timeout);}catch(...){return false;}
 }
 [[nodiscard]]bool IsActive()const noexcept{if(!active_)return false;try{return isActive_?isActive_():false;}catch(...){return false;}}
private:
 void MoveFrom(EventSubscription&&o)noexcept{setActive_=std::move(o.setActive_);setPaused_=std::move(o.setPaused_);waitIdle_=std::move(o.waitIdle_);isActive_=std::move(o.isActive_);active_=o.active_;o.active_=false;}
 std::function<void(bool)>setActive_,setPaused_;std::function<bool(std::chrono::milliseconds)>waitIdle_;std::function<bool()>isActive_;bool active_=false;
};
} // namespace GPlatform::Events
