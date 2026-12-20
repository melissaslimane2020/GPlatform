#include "GPlatform/DependencyGraph/GraphEvents.hpp"
#include <algorithm>
#include <utility>

namespace GPlatform::DependencyGraph {
GraphEventBus::Subscription::~Subscription(){Reset();}
void GraphEventBus::Subscription::Reset()noexcept{
 if(!id_)return;
 if(auto state=state_.lock()){std::lock_guard lock(state->mutex);state->callbacks.erase(id_);}
 id_=0;state_.reset();
}
GraphEventBus::Subscription GraphEventBus::Subscribe(std::function<void(const GraphEvent&)> callback){
 if(!callback)return{};std::lock_guard lock(state_->mutex);const auto id=state_->next_id++;state_->callbacks.emplace(id,std::move(callback));return Subscription{state_,id};
}
void GraphEventBus::Publish(GraphEvent event){
 std::lock_guard lock(state_->mutex);
 if(std::any_of(state_->history.begin(),state_->history.end(),[&](const auto& old){return old.id==event.id;}))return;
 state_->history.push_back(event);Pending pending;pending.event=std::move(event);
 for(const auto&[id,_]:state_->callbacks)pending.targets.push_back(id);
 if(!pending.targets.empty())state_->pending.push_back(std::move(pending));
}
std::size_t GraphEventBus::DispatchPending(std::size_t maximum_events){
 std::unique_lock dispatchLock(dispatch_mutex_,std::try_to_lock);if(!dispatchLock.owns_lock())return 0;
 std::vector<std::pair<GraphEvent,std::vector<std::uint64_t>>> work;
 {std::lock_guard lock(state_->mutex);for(std::size_t i=0;i<state_->pending.size()&&i<maximum_events;++i)work.push_back({state_->pending[i].event,state_->pending[i].targets});}
 std::size_t deliveredCount=0;
 for(const auto&[event,targets]:work)for(auto id:targets){
  std::function<void(const GraphEvent&)> callback;bool done=false;
  {std::lock_guard lock(state_->mutex);auto pending=std::find_if(state_->pending.begin(),state_->pending.end(),[&](const auto& item){return item.event.id==event.id;});if(pending==state_->pending.end())continue;done=pending->delivered.contains(id);auto found=state_->callbacks.find(id);if(found!=state_->callbacks.end())callback=found->second;else pending->delivered.insert(id);}
  if(done||!callback)continue;
  try{callback(event);std::lock_guard lock(state_->mutex);auto pending=std::find_if(state_->pending.begin(),state_->pending.end(),[&](const auto& item){return item.event.id==event.id;});if(pending!=state_->pending.end())pending->delivered.insert(id);++deliveredCount;}
  catch(...){std::lock_guard lock(state_->mutex);auto pending=std::find_if(state_->pending.begin(),state_->pending.end(),[&](const auto& item){return item.event.id==event.id;});if(pending!=state_->pending.end())++pending->attempts[id];}
 }
 {std::lock_guard lock(state_->mutex);std::erase_if(state_->pending,[](const auto& pending){return pending.delivered.size()==pending.targets.size();});}
 return deliveredCount;
}
std::size_t GraphEventBus::PendingCount()const{std::lock_guard lock(state_->mutex);return state_->pending.size();}
std::vector<GraphEvent> GraphEventBus::History()const{std::lock_guard lock(state_->mutex);return state_->history;}
}
