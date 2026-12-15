#pragma once
#include "EventBusConfig.hpp"
#include "EventContext.hpp"
#include "EventMetrics.hpp"
#include "EventMiddlewarePipeline.hpp"
#include "EventQueue.hpp"
#include "EventResult.hpp"
#include "EventSchemaRegistry.hpp"
#include "EventSubscription.hpp"
#include "EventSubscriptionOptions.hpp"
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <stdexcept>
#include <string>
#include <utility>
namespace GPlatform::Events {
enum class EventBusState{Created,Running,Stopping,Stopped};
struct EventBusSnapshot{EventBusState state=EventBusState::Created;EventMetricsSnapshot metrics{};std::size_t subscriptions=0,queued=0;};
class EventBus final{
 struct Slot{std::shared_ptr<std::atomic_bool>active=std::make_shared<std::atomic_bool>(true);std::shared_ptr<std::recursive_mutex>gate=std::make_shared<std::recursive_mutex>();std::function<void(const void*)>callback;EventSubscriptionOptions options;};
 struct State{mutable std::mutex mutex;std::unordered_map<std::type_index,std::vector<std::shared_ptr<Slot>>>slots;EventBusConfig config;EventQueue queue;EventMetrics metrics;EventSchemaRegistry schemas;EventMiddlewarePipeline middleware;std::atomic<EventBusState>lifecycle{EventBusState::Created};std::atomic_bool stopping{false};std::vector<std::thread>workers;explicit State(EventBusConfig c):config(c),queue(c.queue){}};
public:
 explicit EventBus(EventBusConfig config={}):s_(std::make_shared<State>(config)){if(!config.Valid())throw std::invalid_argument("Invalid event bus configuration");s_->lifecycle=EventBusState::Running;try{for(std::size_t i=0;i<config.workerCount;++i)s_->workers.emplace_back([state=s_]{Worker(state);});}catch(...){s_->stopping=true;s_->queue.Close(false);for(auto&w:s_->workers)if(w.joinable())w.join();throw;}}
 EventBus(const EventBus&)=delete;EventBus&operator=(const EventBus&)=delete;~EventBus(){Shutdown(true);}
 template<class T,class F>EventSubscription Subscribe(F&&f,EventSubscriptionOptions options={}){using Fn=std::decay_t<F>;static_assert(std::is_invocable_v<Fn&,const T&>,"Listener must accept const T&");auto slot=std::make_shared<Slot>();slot->options=options;auto fn=std::make_shared<Fn>(std::forward<F>(f));slot->callback=[fn](const void*p){std::invoke(*fn,*static_cast<const T*>(p));};{std::scoped_lock l(s_->mutex);if(s_->stopping)throw std::runtime_error("Event bus is stopping");auto& registrations=s_->slots[typeid(T)];std::erase_if(registrations,[](const auto&existing){return !existing->active->load();});registrations.push_back(slot);}return EventSubscription(slot->active,slot->gate);}
 template<class T,class Predicate,class F>EventSubscription SubscribeFiltered(Predicate predicate,F&&f,EventSubscriptionOptions options={}){return Subscribe<T>([predicate=std::move(predicate),fn=std::forward<F>(f)](const T&e)mutable{if(predicate(e))fn(e);},options);}
 template<class T>EventResult Publish(const T&event,EventContext context={}){return Dispatch<T>(s_,event,context,false);}
 template<class T>EventResult PublishAsync(T event,EventContext context={}){auto s=s_;if(s->stopping)return EventResult::Failure(EventStatus::Stopped,"Event bus is stopping");auto payload=std::make_shared<T>(std::move(event));bool ok=s->queue.Push([s,payload,context=std::move(context)]()mutable{(void)Dispatch<T>(s,*payload,context,true);});if(!ok)return EventResult::Failure(EventStatus::QueueFull,"Event queue is full or closed");s->metrics.Queued();return{EventStatus::Delivered,0,"queued"};}
 EventMiddlewarePipeline&Middleware()noexcept{return s_->middleware;}EventSchemaRegistry&Schemas()noexcept{return s_->schemas;}EventMetricsSnapshot Metrics()const noexcept{return s_->metrics.Snapshot();}
 EventBusSnapshot Snapshot()const{EventBusSnapshot x;x.state=s_->lifecycle.load();x.metrics=Metrics();{std::scoped_lock l(s_->mutex);for(auto&[t,v]:s_->slots){(void)t;for(auto&p:v)if(p->active->load())++x.subscriptions;}}x.queued=s_->queue.Size();return x;}
 void Shutdown(bool drain=true)noexcept{if(!s_||s_->stopping.exchange(true))return;s_->lifecycle=EventBusState::Stopping;s_->queue.Close(drain);for(auto&w:s_->workers)if(w.joinable()){if(w.get_id()==std::this_thread::get_id())w.detach();else w.join();}s_->workers.clear();{std::scoped_lock registry(s_->mutex);for(auto&[type,slots]:s_->slots){(void)type;for(auto&slot:slots){std::scoped_lock invocation(*slot->gate);slot->active->store(false,std::memory_order_release);}}s_->slots.clear();}s_->lifecycle=EventBusState::Stopped;}
private:
 template<class T>static EventResult Dispatch(const std::shared_ptr<State>&s,const T&e,const EventContext&ctx,bool allowDuringDrain){if(s->stopping&&!allowDuringDrain)return EventResult::Failure(EventStatus::Stopped,"Event bus is stopped");std::string error;try{if(s->config.validateSchemas&&!s->schemas.Validate(e,error)){s->metrics.Rejected();return EventResult::Failure(EventStatus::ValidationFailed,error);}}catch(const std::exception&ex){s->metrics.Rejected();return EventResult::Failure(EventStatus::ValidationFailed,ex.what());}catch(...){s->metrics.Rejected();return EventResult::Failure(EventStatus::ValidationFailed,"Schema validator threw an unknown exception");}std::vector<std::shared_ptr<Slot>>slots;{std::scoped_lock l(s->mutex);auto i=s->slots.find(typeid(T));if(i!=s->slots.end())slots=i->second;}std::stable_sort(slots.begin(),slots.end(),[](const auto&a,const auto&b){return a->options.priority<b->options.priority;});auto terminal=[&](){EventResult r{EventStatus::NoSubscribers,0,{}};bool failed=false;for(auto&p:slots){std::scoped_lock invocation(*p->gate);if(!p->active->load())continue;if(p->options.once)p->active->store(false);try{p->callback(&e);++r.delivered;}catch(const std::exception&ex){failed=true;r.message=ex.what();s->metrics.Failed();}catch(...){failed=true;r.message="Unknown listener exception";s->metrics.Failed();}}r.status=failed?EventStatus::ListenerFailed:(r.delivered?EventStatus::Delivered:EventStatus::NoSubscribers);s->metrics.Delivered(r.delivered);{std::scoped_lock registry(s->mutex);auto i=s->slots.find(typeid(T));if(i!=s->slots.end()){std::erase_if(i->second,[](const auto&slot){return !slot->active->load();});if(i->second.empty())s->slots.erase(i);}}return r;};s->metrics.Published();try{return s->middleware.Execute(ctx,terminal);}catch(const std::exception&ex){s->metrics.Failed();return EventResult::Failure(EventStatus::ListenerFailed,ex.what());}catch(...){s->metrics.Failed();return EventResult::Failure(EventStatus::ListenerFailed,"Middleware threw an unknown exception");}}
 static void Worker(const std::shared_ptr<State>&s){std::function<void()>task;while(s->queue.WaitPop(task)){try{task();}catch(...){s->metrics.Failed();}}}
 std::shared_ptr<State>s_;
};
}
