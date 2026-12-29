#include "GPlatform/Subsystems/LifecycleOrchestrator.hpp"
#include <charconv>
#include <exception>
namespace GPlatform::Subsystems {
namespace { SubsystemError err(ErrorCode c,std::string m,const SubsystemId&i=SubsystemId{}){return{c,std::move(m),i.value};} }
LifecycleOrchestrator::~LifecycleOrchestrator() noexcept{if(registry_lease_){try{(void)Shutdown();}catch(...){registry_.EndLifecycle();registry_lease_=false;}}}
void LifecycleOrchestrator::ChangeState(const SubsystemId&i,LifecycleState n){
 auto old=states_[i];if(old==n)return;
 if(!IsValidLifecycleTransition(old,n)){diagnostics_.Record(i,err(ErrorCode::InvalidState,"Illegal lifecycle transition",i));return;}
 states_[i]=n;
 std::vector<std::function<void(const SubsystemId&,LifecycleState,LifecycleState)>> callbacks;
 {std::lock_guard lock(observers_->mutex);for(const auto&[_,entry]:observers_->callbacks)if(entry.state_changed)callbacks.push_back(entry.state_changed);}
 for(auto&callback:callbacks)pending_notifications_.push_back([this,callback,i,old,n]{try{callback(i,old,n);}catch(...){diagnostics_.Record(i,err(ErrorCode::CallbackFailed,"Observer state callback threw",i));}});
}
void LifecycleOrchestrator::QueueFailure(const SubsystemFailure&failure){
 std::vector<std::function<void(const SubsystemFailure&)>> callbacks;
 {std::lock_guard lock(observers_->mutex);for(const auto&[_,entry]:observers_->callbacks)if(entry.failure)callbacks.push_back(entry.failure);}
 for(auto&callback:callbacks)pending_notifications_.push_back([this,callback,failure]{try{callback(failure);}catch(...){diagnostics_.Record(failure.id,err(ErrorCode::CallbackFailed,"Observer failure callback threw",failure.id));}});
}
void LifecycleOrchestrator::DispatchNotifications(){
 std::vector<std::function<void()>> events;
 {std::lock_guard lock(mutex_);events.swap(pending_notifications_);}
 for(auto&event:events)event();
}
ObserverSubscription LifecycleOrchestrator::Subscribe(SubsystemObserverCallbacks callbacks){
 if(!callbacks.state_changed&&!callbacks.failure)return {};
 std::lock_guard lock(observers_->mutex);const auto id=observers_->next_id++;observers_->callbacks.emplace(id,std::move(callbacks));return ObserverSubscription{observers_,id};
}
Result<DependencyPlan>LifecycleOrchestrator::Initialize(std::string_view p,const std::set<std::string>&c){
 std::unique_lock lock(mutex_);
 auto finish=[&](Result<DependencyPlan> result){lock.unlock();DispatchNotifications();return result;};
 if(initialized_)return finish(Result<DependencyPlan>::Failure(err(ErrorCode::InvalidState,"Already initialized")));
 if(!registry_.BeginLifecycle())return finish(Result<DependencyPlan>::Failure(err(ErrorCode::Busy,"Another lifecycle orchestrator already owns this registry")));registry_lease_=true;
 auto plan=DependencyResolver::Resolve(registry_,p,c);
 if(!plan){registry_.EndLifecycle();registry_lease_=false;return finish(plan);}
 plan_=plan.Value();StartupTransaction tx;
 for(auto&i:plan_.startup_order){
  auto d=registry_.Find(i);if(!d)continue;auto t=std::chrono::steady_clock::now();Result<void>r=Result<void>::Success();
  try{r=d->lifecycle.initialize();}catch(const std::exception&e){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,e.what(),i));}catch(...){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,"Initialize callback threw",i));}
  metrics_.Add(i,std::chrono::steady_clock::now()-t,{},{},{},!r);
  if(!r){diagnostics_.Record(i,r.Error());QueueFailure({i,r.Error(),0});for(auto&done:tx.Completed())ChangeState(done,LifecycleState::Stopping);auto rollbackFailures=RollbackManager::Rollback(registry_,tx);std::set<SubsystemId>rollbackFailedIds;for(const auto&cleanupFailure:rollbackFailures){SubsystemId cleanupId{cleanupFailure.subsystem};rollbackFailedIds.insert(cleanupId);diagnostics_.Record(cleanupId,cleanupFailure);QueueFailure({cleanupId,cleanupFailure,0});}for(auto&done:tx.Completed()){if(!rollbackFailedIds.contains(done))ChangeState(done,LifecycleState::Stopping);ChangeState(done,rollbackFailedIds.contains(done)?LifecycleState::Failed:LifecycleState::Stopped);}ChangeState(i,LifecycleState::Failed);registry_.EndLifecycle();registry_lease_=false;return finish(Result<DependencyPlan>::Failure(r.Error()));}
  tx.Commit(i);ChangeState(i,LifecycleState::Initialized);
 }
 initialized_=true;return finish(Result<DependencyPlan>::Success(plan_));
}
Result<void>LifecycleOrchestrator::Start(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!initialized_||running_)return finish(Result<void>::Failure(err(ErrorCode::InvalidState,"Start requires initialized state")));
 StartupTransaction tx;
 for(auto&i:plan_.startup_order){
  auto d=registry_.Find(i);if(!d)continue;auto t=std::chrono::steady_clock::now();Result<void>r=Result<void>::Success();
  try{if(d->lifecycle.start)r=d->lifecycle.start();}catch(const std::exception&e){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,e.what(),i));}catch(...){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,"Start callback threw",i));}
  metrics_.Add(i,{},std::chrono::steady_clock::now()-t,{},{},!r);
  if(!r){
   diagnostics_.Record(i,r.Error());QueueFailure({i,r.Error(),0});auto primary=r.Error();
   for(auto x=tx.Completed().rbegin();x!=tx.Completed().rend();++x){
    ChangeState(*x,LifecycleState::Stopping);bool stopped=true;
    if(auto q=registry_.Find(*x)){
     std::optional<SubsystemError> cleanupFailure;
     try{
      if(q->lifecycle.stop_result){auto result=q->lifecycle.stop_result();if(!result)cleanupFailure=result.Error();}
      else if(q->lifecycle.stop)q->lifecycle.stop();
     }catch(const std::exception&e){cleanupFailure=err(ErrorCode::CallbackFailed,std::string("Rollback stop failed: ")+e.what(),*x);}
      catch(...){cleanupFailure=err(ErrorCode::CallbackFailed,"Rollback stop callback threw",*x);}
     if(cleanupFailure){diagnostics_.Record(*x,*cleanupFailure);QueueFailure({*x,*cleanupFailure,0});primary.recovery_failures.push_back(x->value+": "+cleanupFailure->message);stopped=false;}
    }
    ChangeState(*x,stopped?LifecycleState::Initialized:LifecycleState::Failed);
   }
   ChangeState(i,LifecycleState::Failed);return finish(Result<void>::Failure(std::move(primary)));
  }
  tx.Commit(i);ChangeState(i,LifecycleState::Running);
 }
 running_=true;return finish(Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Stop(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!running_)return finish(Result<void>::Failure(err(ErrorCode::InvalidState,"Not running")));
 std::optional<SubsystemError>first;
 auto record=[&](const SubsystemError&failure){if(!first)first=failure;else first->recovery_failures.push_back(failure.subsystem+": "+failure.message);};
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){
  ChangeState(i,LifecycleState::Stopping);auto t=std::chrono::steady_clock::now();std::optional<SubsystemError>failure;
  try{
   if(d->lifecycle.stop_result){auto result=d->lifecycle.stop_result();if(!result)failure=result.Error();}
   else if(d->lifecycle.stop)d->lifecycle.stop();
  }catch(const std::exception&e){failure=err(ErrorCode::CallbackFailed,e.what(),i);}
   catch(...){failure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);}
  const bool failed=failure.has_value();
  if(failure){diagnostics_.Record(i,*failure);QueueFailure({i,*failure,0});record(*failure);}
  metrics_.Add(i,{},{},std::chrono::steady_clock::now()-t,{},failed);
  ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Initialized);
 }
 running_=false;return finish(first?Result<void>::Failure(std::move(*first)):Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Shutdown(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!initialized_&&!registry_lease_)return finish(Result<void>::Success());
 std::optional<SubsystemError>first;
 auto record=[&](const SubsystemError&failure){if(!first)first=failure;else first->recovery_failures.push_back(failure.subsystem+": "+failure.message);};
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){
  const auto previous=states_.find(i);bool failed=previous!=states_.end()&&previous->second==LifecycleState::Failed;
  if(previous!=states_.end()&&IsValidLifecycleTransition(previous->second,LifecycleState::Stopping))ChangeState(i,LifecycleState::Stopping);
  auto stopTime=std::chrono::steady_clock::now();
  if(running_){
   std::optional<SubsystemError>stopFailure;
   try{
    if(d->lifecycle.stop_result){auto result=d->lifecycle.stop_result();if(!result)stopFailure=result.Error();}
    else if(d->lifecycle.stop)d->lifecycle.stop();
   }catch(const std::exception&e){stopFailure=err(ErrorCode::CallbackFailed,e.what(),i);}
    catch(...){stopFailure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);}
   if(stopFailure){diagnostics_.Record(i,*stopFailure);QueueFailure({i,*stopFailure,0});record(*stopFailure);failed=true;}
  }
  const auto stopElapsed=std::chrono::steady_clock::now()-stopTime;
  auto shutdownTime=std::chrono::steady_clock::now();std::optional<SubsystemError>shutdownFailure;
  try{
   if(d->lifecycle.shutdown_result){auto result=d->lifecycle.shutdown_result();if(!result)shutdownFailure=result.Error();}
   else if(d->lifecycle.shutdown)d->lifecycle.shutdown();
  }catch(const std::exception&e){shutdownFailure=err(ErrorCode::CallbackFailed,e.what(),i);}
   catch(...){shutdownFailure=err(ErrorCode::CallbackFailed,"Shutdown callback threw",i);}
  if(shutdownFailure){diagnostics_.Record(i,*shutdownFailure);QueueFailure({i,*shutdownFailure,0});record(*shutdownFailure);failed=true;}
  metrics_.Add(i,{},{},running_?stopElapsed:std::chrono::nanoseconds{},std::chrono::steady_clock::now()-shutdownTime,failed);
  ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Stopped);
 }
 running_=initialized_=false;if(registry_lease_){registry_.EndLifecycle();registry_lease_=false;}
 return finish(first?Result<void>::Failure(std::move(*first)):Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Recover(const SubsystemId&i){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(running_)return finish(Result<void>::Failure(err(ErrorCode::Busy,"Stop before recovery",i)));
 auto current=states_.find(i);if(current==states_.end()||(current->second!=LifecycleState::Failed&&current->second!=LifecycleState::Quarantined))return finish(Result<void>::Failure(err(ErrorCode::InvalidState,"Subsystem is not recoverable",i)));
 initialized_=false;ChangeState(i,LifecycleState::Registered);return finish(Result<void>::Success());
}
LifecycleState LifecycleOrchestrator::State(const SubsystemId&i)const{std::lock_guard l(mutex_);auto f=states_.find(i);return f==states_.end()?LifecycleState::Registered:f->second;}
std::vector<SubsystemSnapshot>LifecycleOrchestrator::Snapshot()const{std::lock_guard l(mutex_);return SubsystemSnapshotStore::Capture(registry_,states_);}
}
