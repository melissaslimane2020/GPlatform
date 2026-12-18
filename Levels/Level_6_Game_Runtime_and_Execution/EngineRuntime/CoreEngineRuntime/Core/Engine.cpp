#include "Engine/Runtime/Engine.hpp"
#include <exception>
#include <cmath>
#include <limits>
#include <queue>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <algorithm>
namespace Engine {
EngineRuntime::~EngineRuntime(){shutdown();}
Result<void> EngineRuntime::add_subsystem(std::unique_ptr<ISubsystem> s){return add_subsystem(std::move(s),{});}
Result<void> EngineRuntime::add_subsystem(std::unique_ptr<ISubsystem> s,std::vector<std::string> deps){
 std::lock_guard lifecycle_lock(snapshot_mutex_);
 if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Subsystem registration is closed");
 if(!s)return Result<void>::failure(ErrorCode::InvalidArgument,"Null subsystem");
 const auto name=s->name();if(name.empty()||name.size()>128)return Result<void>::failure(ErrorCode::InvalidArgument,"Subsystem name must contain 1..128 bytes");
 for(const auto& x:systems_)if(x->name()==name)return Result<void>::failure(ErrorCode::AlreadyExists,"Duplicate subsystem",std::string(name));
 std::unordered_set<std::string> unique;
 for(const auto& d:deps)if(d.empty()||d.size()>128||d==name||!unique.insert(d).second)return Result<void>::failure(ErrorCode::InvalidArgument,"Invalid, self-referential, or duplicate subsystem dependency",std::string(name));
 systems_.push_back(std::move(s));dependencies_.push_back(std::move(deps));health_.push_back(SubsystemHealth::Registered);return Result<void>::success();
}
Result<std::vector<std::size_t>> EngineRuntime::build_execution_order()const{
 const auto count=systems_.size();std::unordered_map<std::string,std::size_t> indices;indices.reserve(count);
 for(std::size_t i=0;i<count;++i)indices.emplace(std::string(systems_[i]->name()),i);
 std::vector<std::vector<std::size_t>> dependents(count);std::vector<std::size_t> indegree(count,0);
 for(std::size_t i=0;i<count;++i)for(const auto& name:dependencies_[i]){
  const auto found=indices.find(name);if(found==indices.end())return Result<std::vector<std::size_t>>::failure(ErrorCode::InvalidArgument,"Unknown subsystem dependency",std::string(systems_[i]->name())+" -> "+name);
  dependents[found->second].push_back(i);++indegree[i];
 }
 std::priority_queue<std::size_t,std::vector<std::size_t>,std::greater<>> ready;
 for(std::size_t i=0;i<count;++i)if(indegree[i]==0)ready.push(i);
 std::vector<std::size_t> order;order.reserve(count);
 while(!ready.empty()){const auto current=ready.top();ready.pop();order.push_back(current);for(const auto next:dependents[current])if(--indegree[next]==0)ready.push(next);}
 if(order.size()!=count)return Result<std::vector<std::size_t>>::failure(ErrorCode::InvalidArgument,"Subsystem dependency graph contains a cycle");
 return Result<std::vector<std::size_t>>::success(std::move(order));
}
Result<void> EngineRuntime::set_fault_isolation_policy(FaultIsolationPolicy p){std::lock_guard lifecycle_lock(snapshot_mutex_);if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Fault isolation policy is immutable after initialization starts");if(static_cast<unsigned>(p)>static_cast<unsigned>(FaultIsolationPolicy::QuarantineSubsystem))return Result<void>::failure(ErrorCode::InvalidArgument,"Unknown fault isolation policy");fault_policy_=p;return Result<void>::success();}
Result<void> EngineRuntime::set_deterministic_execution(std::uint32_t n,std::uint32_t d,std::uint64_t seed){std::lock_guard lifecycle_lock(snapshot_mutex_);if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Deterministic execution must be configured before initialization");if(n==0||d==0)return Result<void>::failure(ErrorCode::InvalidArgument,"Tick rate numerator and denominator must be positive");const double step=static_cast<double>(d)/static_cast<double>(n);if(!(step>0.0)||!std::isfinite(step))return Result<void>::failure(ErrorCode::InvalidArgument,"Tick rate produces an invalid fixed step");deterministic_mode_=true;tick_rate_numerator_=n;tick_rate_denominator_=d;fixed_delta_=step;rng_state_=seed;return Result<void>::success();}
std::uint64_t EngineRuntime::random_u64()noexcept{rng_state_+=0x9E3779B97F4A7C15ull;std::uint64_t z=rng_state_;z=(z^(z>>30))*0xBF58476D1CE4E5B9ull;z=(z^(z>>27))*0x94D049BB133111EBull;return z^(z>>31);}
double EngineRuntime::random_unit()noexcept{return static_cast<double>(random_u64()>>11)*(1.0/9007199254740992.0);}
Result<void> EngineRuntime::initialize(std::size_t n){
 std::unique_lock lifecycle_lock(snapshot_mutex_);
 if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Invalid initialize transition");
 auto planned=build_execution_order();if(!planned)return Result<void>::failure(planned.error());execution_order_=std::move(planned.value());for(auto& system:systems_)system->bind_memory_manager(memory_);state_=EngineState::Initializing;observability_.set_engine_state("initializing");
 try{workers_=std::make_unique<ThreadPool>(n);}catch(const std::exception& e){state_=EngineState::Failed;observability_.set_engine_state("failed");observability_.record_event("error",{},"worker pool creation failed");return Result<void>::failure(ErrorCode::Internal,e.what(),"worker pool creation");}catch(...){state_=EngineState::Failed;observability_.set_engine_state("failed");observability_.record_event("error",{},"worker pool creation failed");return Result<void>::failure(ErrorCode::Internal,"Worker pool creation failed");}
 if(!advanced_events_.start()){workers_->shutdown();workers_.reset();state_=EngineState::Failed;observability_.set_engine_state("failed");observability_.record_event("error",{},"advanced event dispatcher startup failed");return Result<void>::failure(ErrorCode::Internal,"Advanced event dispatcher startup failed");}
 for(const auto i:execution_order_){
  const auto init_begin=std::chrono::steady_clock::now();
  Result<void> r=Result<void>::success();try{r=systems_[i]->initialize();}catch(const std::exception& e){r=Result<void>::failure(ErrorCode::Internal,e.what(),std::string(systems_[i]->name()));}catch(...){r=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem initialization exception",std::string(systems_[i]->name()));}
  const auto init_ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-init_begin).count());observability_.record_initialize(systems_[i]->name(),init_ns,static_cast<bool>(r));
  if(!r){observability_.record_event("error",systems_[i]->name(),r.error().message);lifecycle_lock.unlock();advanced_events_.stop();if(workers_)workers_->shutdown();lifecycle_lock.lock();if(workers_)workers_.reset();const auto failed_stop=std::chrono::steady_clock::now();systems_[i]->shutdown();observability_.record_shutdown(systems_[i]->name(),static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-failed_stop).count()));health_[i]=SubsystemHealth::Stopped;while(!initialized_order_.empty()){const auto previous=initialized_order_.back();initialized_order_.pop_back();const auto rollback_stop=std::chrono::steady_clock::now();systems_[previous]->shutdown();observability_.record_shutdown(systems_[previous]->name(),static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-rollback_stop).count()));health_[previous]=SubsystemHealth::Stopped;}state_=EngineState::Failed;return Result<void>::failure(r.error());}
  health_[i]=SubsystemHealth::Initialized;initialized_order_.push_back(i);
 }
 state_=EngineState::Initialized;observability_.set_engine_state("initialized");return Result<void>::success();
}
Result<void> EngineRuntime::start(){
 std::lock_guard lifecycle_lock(snapshot_mutex_);
 if(state_!=EngineState::Initialized&&state_!=EngineState::Paused)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not initialized or paused");
 const auto previous_state=state_;
 for(const auto i:execution_order_){
  if(health_[i]!=SubsystemHealth::Initialized)continue;
  Result<void> result=Result<void>::success();
  try{result=systems_[i]->start();}
  catch(const std::exception& e){result=Result<void>::failure(ErrorCode::Internal,e.what(),std::string(systems_[i]->name()));}
  catch(...){result=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem start exception",std::string(systems_[i]->name()));}
  if(!result){
   systems_[i]->stop();
   while(!started_order_.empty()){const auto previous=started_order_.back();started_order_.pop_back();systems_[previous]->stop();}
   state_=previous_state;
   observability_.record_event("error",systems_[i]->name(),"subsystem start failed; started subsystems rolled back");
   return Result<void>::failure(result.error());
  }
  started_order_.push_back(i);
 }
 clock_.reset();state_=EngineState::Running;observability_.set_engine_state("running");return Result<void>::success();
}
Result<void> EngineRuntime::stop(){
 std::lock_guard lifecycle_lock(snapshot_mutex_);
 if(state_==EngineState::Paused)return Result<void>::success();
 if(state_!=EngineState::Running)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not running");
 while(!started_order_.empty()){const auto i=started_order_.back();started_order_.pop_back();systems_[i]->stop();}
 state_=EngineState::Paused;observability_.set_engine_state("paused");return Result<void>::success();
}
Result<void> EngineRuntime::tick(){
 std::lock_guard snapshot_lock(snapshot_mutex_);
 if(state_!=EngineState::Running)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not running");
 if(tick_count_==std::numeric_limits<std::uint64_t>::max())return Result<void>::failure(ErrorCode::InvalidState,"Simulation tick counter exhausted");
 const auto tick_begin=std::chrono::steady_clock::now();
 const auto dt=deterministic_mode_?fixed_delta_:clock_.tick();++tick_count_;
 auto deactivate=[this](std::size_t index){const auto it=std::find(started_order_.begin(),started_order_.end(),index);if(it!=started_order_.end()){systems_[index]->stop();started_order_.erase(it);}};
 for(const auto i:execution_order_){
  if(health_[i]!=SubsystemHealth::Initialized)continue;
  std::string unavailable_dependency;
  for(const auto& dependency:dependencies_[i]){
   for(std::size_t j=0;j<systems_.size();++j)if(systems_[j]->name()==dependency&&health_[j]!=SubsystemHealth::Initialized){unavailable_dependency=dependency;break;}
   if(!unavailable_dependency.empty())break;
  }
  if(!unavailable_dependency.empty()){
   deactivate(i);const auto quarantine_stop=std::chrono::steady_clock::now();systems_[i]->shutdown();observability_.record_shutdown(systems_[i]->name(),static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-quarantine_stop).count()));health_[i]=SubsystemHealth::Quarantined;
   observability_.record_event("quarantine",systems_[i]->name(),"dependency is not healthy");
   Error fault{ErrorCode::InvalidState,"Subsystem dependency is not healthy",unavailable_dependency};
   if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),std::move(fault),tick_count_});
   continue;
  }
  const auto update_begin=std::chrono::steady_clock::now();
  try{
   systems_[i]->update(dt);
   const auto ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-update_begin).count());
   observability_.record_update(systems_[i]->name(),ns,true);
  }catch(const std::exception& e){
   const auto ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-update_begin).count());
   observability_.record_update(systems_[i]->name(),ns,false);observability_.record_event("error",systems_[i]->name(),e.what());
   Error fault{ErrorCode::Internal,e.what(),std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});
   if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;observability_.set_engine_state("failed");const auto total=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-tick_begin).count());observability_.record_tick(total,tick_count_);return Result<void>::failure(std::move(fault));}
   deactivate(i);const auto quarantine_stop=std::chrono::steady_clock::now();systems_[i]->shutdown();observability_.record_shutdown(systems_[i]->name(),static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-quarantine_stop).count()));health_[i]=SubsystemHealth::Quarantined;
  }catch(...){
   const auto ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-update_begin).count());
   observability_.record_update(systems_[i]->name(),ns,false);observability_.record_event("error",systems_[i]->name(),"unknown subsystem update exception");
   Error fault{ErrorCode::Internal,"Unknown subsystem update exception",std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});
   if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;observability_.set_engine_state("failed");const auto total=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-tick_begin).count());observability_.record_tick(total,tick_count_);return Result<void>::failure(std::move(fault));}
   deactivate(i);const auto quarantine_stop=std::chrono::steady_clock::now();systems_[i]->shutdown();observability_.record_shutdown(systems_[i]->name(),static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-quarantine_stop).count()));health_[i]=SubsystemHealth::Quarantined;
  }
 }
 const auto total=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-tick_begin).count());
 observability_.record_tick(total,tick_count_);
 return Result<void>::success();
}
Result<EngineRuntimeSnapshot> EngineRuntime::capture_snapshot()const{
 std::lock_guard lock(snapshot_mutex_);if(state_!=EngineState::Initialized&&state_!=EngineState::Paused&&state_!=EngineState::Running)return Result<EngineRuntimeSnapshot>::failure(ErrorCode::InvalidState,"Snapshots require an initialized or running runtime");
 EngineRuntimeSnapshot s;s.tick_count=tick_count_;s.deterministic=deterministic_mode_;s.tick_rate_numerator=tick_rate_numerator_;s.tick_rate_denominator=tick_rate_denominator_;s.rng_state=rng_state_;s.fault_policy=fault_policy_;s.faults=faults_;s.subsystems.reserve(systems_.size());
 for(std::size_t i=0;i<systems_.size();++i){Result<Serialization::Value> v=Result<Serialization::Value>::failure(ErrorCode::Internal,"Subsystem snapshot failed");try{v=systems_[i]->capture_state();}catch(const std::exception& e){return Result<EngineRuntimeSnapshot>::failure(ErrorCode::Internal,e.what(),std::string(systems_[i]->name()));}catch(...){return Result<EngineRuntimeSnapshot>::failure(ErrorCode::Internal,"Unknown subsystem snapshot exception",std::string(systems_[i]->name()));}if(!v)return Result<EngineRuntimeSnapshot>::failure(v.error());s.subsystems.push_back({std::string(systems_[i]->name()),health_[i],std::move(v.value())});}
 return Result<EngineRuntimeSnapshot>::success(std::move(s));
}
Result<void> EngineRuntime::restore_snapshot(const EngineRuntimeSnapshot& snapshot){
 std::lock_guard lock(snapshot_mutex_);
 if(state_!=EngineState::Initialized||tick_count_!=0)return Result<void>::failure(ErrorCode::InvalidState,"Restore is allowed only after initialization and before the first tick");
 if(snapshot.version!=EngineRuntimeSnapshot::CurrentVersion||snapshot.tick_rate_numerator==0||snapshot.tick_rate_denominator==0||snapshot.subsystems.size()!=systems_.size()||snapshot.faults.size()>256||static_cast<unsigned>(snapshot.fault_policy)>static_cast<unsigned>(FaultIsolationPolicy::QuarantineSubsystem))return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot metadata or subsystem count is incompatible");
 for(const auto& f:snapshot.faults)if(f.subsystem.size()>128||f.error.message.size()>4096||f.error.context.size()>4096||static_cast<unsigned>(f.error.code)>static_cast<unsigned>(ErrorCode::Internal))return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot contains an invalid fault record");
 const double delta=static_cast<double>(snapshot.tick_rate_denominator)/static_cast<double>(snapshot.tick_rate_numerator);if(snapshot.deterministic&&(!(delta>0.0)||!std::isfinite(delta)))return Result<void>::failure(ErrorCode::CorruptData,"Snapshot contains an invalid fixed timestep");
 std::vector<Serialization::Value> rollback;rollback.reserve(systems_.size());
 for(std::size_t i=0;i<systems_.size();++i){const auto& entry=snapshot.subsystems[i];if(entry.name!=systems_[i]->name()||(entry.health!=SubsystemHealth::Initialized&&entry.health!=SubsystemHealth::Quarantined))return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot subsystem identity or health does not match runtime",entry.name);Result<void> valid=Result<void>::success();Result<Serialization::Value> previous=Result<Serialization::Value>::failure(ErrorCode::Internal,"Subsystem rollback capture failed");try{valid=systems_[i]->validate_restore_state(entry.state);if(!valid)return valid;previous=systems_[i]->capture_state();}catch(const std::exception& e){return Result<void>::failure(ErrorCode::Internal,e.what(),entry.name);}catch(...){return Result<void>::failure(ErrorCode::Internal,"Unknown exception while validating snapshot",entry.name);}if(!previous)return Result<void>::failure(previous.error());rollback.push_back(std::move(previous.value()));}
 std::size_t applied=0;for(;applied<systems_.size();++applied){Result<void> restored=Result<void>::failure(ErrorCode::Internal,"Subsystem restore failed");try{restored=systems_[applied]->restore_state(snapshot.subsystems[applied].state);}catch(const std::exception& e){restored=Result<void>::failure(ErrorCode::Internal,e.what(),snapshot.subsystems[applied].name);}catch(...){restored=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem restore exception",snapshot.subsystems[applied].name);}if(!restored){bool ok=true;for(std::size_t rollback_index=applied+1;rollback_index>0;--rollback_index){const auto index=rollback_index-1;try{if(!systems_[index]->restore_state(rollback[index]))ok=false;}catch(...){ok=false;}}if(!ok)return Result<void>::failure(ErrorCode::Internal,"Snapshot restore failed and subsystem rollback was incomplete",restored.error().message);return restored;}}
 for(std::size_t i=0;i<systems_.size();++i){if(snapshot.subsystems[i].health==SubsystemHealth::Quarantined){systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}else health_[i]=SubsystemHealth::Initialized;}
 tick_count_=snapshot.tick_count;deterministic_mode_=snapshot.deterministic;tick_rate_numerator_=snapshot.tick_rate_numerator;tick_rate_denominator_=snapshot.tick_rate_denominator;fixed_delta_=delta;rng_state_=snapshot.rng_state;fault_policy_=snapshot.fault_policy;faults_=snapshot.faults;observability_.set_tick_count(tick_count_);return Result<void>::success();
}
void EngineRuntime::shutdown()noexcept{
 std::unique_lock lock(snapshot_mutex_);
 if(state_==EngineState::Stopped||state_==EngineState::Stopping)return;
 if(state_==EngineState::Created){state_=EngineState::Stopped;observability_.set_engine_state("stopped");return;}
 state_=EngineState::Stopping;observability_.set_engine_state("stopping");
 // Quiesce asynchronous producers first, then drain and join worker tasks while
 // every subsystem they may reference is still initialized. Tearing down
 // subsystem state before joining workers permits use-after-shutdown races.
 lock.unlock();
 advanced_events_.stop();
 if(workers_)workers_->shutdown();
 lock.lock();
 if(workers_)workers_.reset();
 while(!started_order_.empty()){const auto i=started_order_.back();started_order_.pop_back();systems_[i]->stop();}
 while(!initialized_order_.empty()){const auto i=initialized_order_.back();initialized_order_.pop_back();if(health_[i]==SubsystemHealth::Initialized){const auto begin=std::chrono::steady_clock::now();systems_[i]->shutdown();const auto ns=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count());observability_.record_shutdown(systems_[i]->name(),ns);}if(health_[i]!=SubsystemHealth::Quarantined)health_[i]=SubsystemHealth::Stopped;}
 state_=EngineState::Stopped;observability_.set_engine_state("stopped");
}
}
