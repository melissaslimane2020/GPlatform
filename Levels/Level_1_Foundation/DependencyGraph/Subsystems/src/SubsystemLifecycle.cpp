#include "GPlatform/Subsystems/Subsystems.hpp"
#include <charconv>
#include <exception>
namespace GPlatform::Subsystems {
namespace { SubsystemError err(ErrorCode c,std::string m,const SubsystemId&i={}){return{c,std::move(m),i.value};} }
LifecycleOrchestrator::~LifecycleOrchestrator() noexcept{if(registry_lease_){try{(void)Shutdown();}catch(...){registry_.EndLifecycle();registry_lease_=false;}}}
void LifecycleOrchestrator::ChangeState(const SubsystemId&i,LifecycleState n){
 auto old=states_[i];if(old==n)return;
 const bool allowed=(old==LifecycleState::Registered&&(n==LifecycleState::Initialized||n==LifecycleState::Failed||n==LifecycleState::Quarantined))||
  (old==LifecycleState::Initialized&&(n==LifecycleState::Running||n==LifecycleState::Stopping||n==LifecycleState::Stopped||n==LifecycleState::Failed||n==LifecycleState::Quarantined))||
  (old==LifecycleState::Running&&(n==LifecycleState::Stopping||n==LifecycleState::Failed))||
  (old==LifecycleState::Stopping&&(n==LifecycleState::Initialized||n==LifecycleState::Stopped||n==LifecycleState::Failed))||
  (old==LifecycleState::Stopped&&(n==LifecycleState::Registered||n==LifecycleState::Quarantined))||
  (old==LifecycleState::Failed&&(n==LifecycleState::Stopping||n==LifecycleState::Stopped||n==LifecycleState::Registered||n==LifecycleState::Quarantined))||
  (old==LifecycleState::Quarantined&&n==LifecycleState::Registered);
 if(!allowed){diagnostics_.Record(i,err(ErrorCode::InvalidState,"Illegal lifecycle transition",i));return;}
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
  if(!r){diagnostics_.Record(i,r.Error());QueueFailure({i,r.Error(),0});auto rollbackFailures=RollbackManager::Rollback(registry_,tx);std::set<SubsystemId>rollbackFailedIds;for(const auto&cleanupFailure:rollbackFailures){SubsystemId cleanupId{cleanupFailure.subsystem};rollbackFailedIds.insert(cleanupId);diagnostics_.Record(cleanupId,cleanupFailure);QueueFailure({cleanupId,cleanupFailure,0});}for(auto&done:tx.Completed()){if(!rollbackFailedIds.contains(done))ChangeState(done,LifecycleState::Stopping);ChangeState(done,rollbackFailedIds.contains(done)?LifecycleState::Failed:LifecycleState::Stopped);}ChangeState(i,LifecycleState::Failed);registry_.EndLifecycle();registry_lease_=false;return finish(Result<DependencyPlan>::Failure(r.Error()));}
  tx.Commit(i);ChangeState(i,LifecycleState::Initialized);
 }
 initialized_=true;return finish(Result<DependencyPlan>::Success(plan_));
}
Result<void>LifecycleOrchestrator::Start(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!initialized_||running_)return finish(Result<void>::Failure(err(ErrorCode::InvalidState,"Start requires initialized state")));
 StartupTransaction tx;
 for(auto&i:plan_.startup_order){auto d=registry_.Find(i);if(!d)continue;auto t=std::chrono::steady_clock::now();Result<void>r=Result<void>::Success();try{if(d->lifecycle.start)r=d->lifecycle.start();}catch(const std::exception&e){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,e.what(),i));}catch(...){r=Result<void>::Failure(err(ErrorCode::CallbackFailed,"Start callback threw",i));}
  metrics_.Add(i,{},std::chrono::steady_clock::now()-t,{},{},!r);
  if(!r){
   diagnostics_.Record(i,r.Error());QueueFailure({i,r.Error(),0});auto primary=r.Error();bool recoveryFailed=false;
   for(auto x=tx.Completed().rbegin();x!=tx.Completed().rend();++x){ChangeState(*x,LifecycleState::Stopping);bool stopped=true;if(auto q=registry_.Find(*x)){try{if(q->lifecycle.stop)q->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,std::string("Rollback stop failed: ")+e.what(),*x);diagnostics_.Record(*x,failure);QueueFailure({*x,failure,0});primary.recovery_failures.push_back(x->value+": "+failure.message);stopped=false;recoveryFailed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Rollback stop callback threw",*x);diagnostics_.Record(*x,failure);QueueFailure({*x,failure,0});primary.recovery_failures.push_back(x->value+": "+failure.message);stopped=false;recoveryFailed=true;}}ChangeState(*x,stopped?LifecycleState::Initialized:LifecycleState::Failed);}
   ChangeState(i,LifecycleState::Failed);(void)recoveryFailed;return finish(Result<void>::Failure(std::move(primary)));
  }
  tx.Commit(i);ChangeState(i,LifecycleState::Running);
 }
 running_=true;return finish(Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Stop(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!running_)return finish(Result<void>::Failure(err(ErrorCode::InvalidState,"Not running")));
 std::optional<SubsystemError>first;
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){ChangeState(i,LifecycleState::Stopping);auto t=std::chrono::steady_clock::now();bool failed=false;try{if(d->lifecycle.stop)d->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}metrics_.Add(i,{},{},std::chrono::steady_clock::now()-t,{},failed);ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Initialized);}
 running_=false;return finish(first?Result<void>::Failure(*first):Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Shutdown(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!initialized_&&!registry_lease_)return finish(Result<void>::Success());
 std::optional<SubsystemError>first;
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){bool failed=false;
  if(running_&&d->lifecycle.stop){ChangeState(i,LifecycleState::Stopping);try{d->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}}
  try{d->lifecycle.shutdown();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Shutdown callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}
  ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Stopped);
 }
 running_=initialized_=false;if(registry_lease_){registry_.EndLifecycle();registry_lease_=false;}
 return finish(first?Result<void>::Failure(*first):Result<void>::Success());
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
