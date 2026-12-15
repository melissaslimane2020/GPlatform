#include "Engine/Runtime/Engine.hpp"
#include <exception>
#include <cmath>
#include <limits>
#include <cmath>
namespace Engine {
EngineRuntime::~EngineRuntime(){shutdown();}
Result<void> EngineRuntime::add_subsystem(std::unique_ptr<ISubsystem> s){
 if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Subsystem registration is closed");
 if(!s)return Result<void>::failure(ErrorCode::InvalidArgument,"Null subsystem");
 const auto name=s->name();if(name.empty()||name.size()>128)return Result<void>::failure(ErrorCode::InvalidArgument,"Subsystem name must contain 1..128 bytes");
 for(auto& x:systems_)if(x->name()==name)return Result<void>::failure(ErrorCode::AlreadyExists,"Duplicate subsystem",std::string(name));
 systems_.push_back(std::move(s));health_.push_back(SubsystemHealth::Registered);return Result<void>::success();
}
Result<void> EngineRuntime::set_fault_isolation_policy(FaultIsolationPolicy p){if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Fault isolation policy is immutable after initialization starts");fault_policy_=p;return Result<void>::success();}
Result<void> EngineRuntime::set_deterministic_execution(std::uint32_t numerator,std::uint32_t denominator,std::uint64_t seed){if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Deterministic execution must be configured before initialization");if(numerator==0||denominator==0)return Result<void>::failure(ErrorCode::InvalidArgument,"Tick rate numerator and denominator must be positive");const double step=static_cast<double>(denominator)/static_cast<double>(numerator);if(!(step>0.0)||!std::isfinite(step))return Result<void>::failure(ErrorCode::InvalidArgument,"Tick rate produces an invalid fixed step");deterministic_mode_=true;tick_rate_numerator_=numerator;tick_rate_denominator_=denominator;fixed_delta_=step;rng_state_=seed;return Result<void>::success();}
std::uint64_t EngineRuntime::random_u64()noexcept{rng_state_+=0x9E3779B97F4A7C15ull;std::uint64_t z=rng_state_;z=(z^(z>>30))*0xBF58476D1CE4E5B9ull;z=(z^(z>>27))*0x94D049BB133111EBull;return z^(z>>31);}
double EngineRuntime::random_unit()noexcept{return static_cast<double>(random_u64()>>11)*(1.0/9007199254740992.0);}
Result<void> EngineRuntime::initialize(std::size_t n){
 if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Invalid initialize transition");state_=EngineState::Initializing;
 try{workers_=std::make_unique<ThreadPool>(n);}catch(const std::exception& e){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,e.what(),"worker pool creation");}catch(...){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,"Worker pool creation failed");}
 if(!advanced_events_.start()){workers_->shutdown();workers_.reset();state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,"Advanced event dispatcher startup failed");}
 for(auto& s:systems_){Result<void> r=Result<void>::success();try{r=s->initialize();}catch(const std::exception& e){r=Result<void>::failure(ErrorCode::Internal,e.what(),std::string(s->name()));}catch(...){r=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem initialization exception",std::string(s->name()));}
  if(!r){while(initialized_count_){const auto i=--initialized_count_;systems_[i]->shutdown();health_[i]=SubsystemHealth::Stopped;}advanced_events_.stop();workers_->shutdown();workers_.reset();state_=EngineState::Failed;return Result<void>::failure(r.error());}
  const auto i=initialized_count_++;health_[i]=SubsystemHealth::Initialized;
 }
 state_=EngineState::Initialized;return Result<void>::success();
}
Result<void> EngineRuntime::start(){if(state_!=EngineState::Initialized)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not initialized");clock_.reset();state_=EngineState::Running;return Result<void>::success();}
Result<void> EngineRuntime::tick(){
 std::lock_guard snapshot_lock(snapshot_mutex_);
 if(state_!=EngineState::Running)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not running");if(tick_count_==std::numeric_limits<std::uint64_t>::max())return Result<void>::failure(ErrorCode::InvalidState,"Simulation tick counter exhausted");const auto dt=deterministic_mode_?fixed_delta_:clock_.tick();++tick_count_;
 for(std::size_t i=0;i<systems_.size();++i){if(health_[i]!=SubsystemHealth::Initialized)continue;
  try{systems_[i]->update(dt);}
  catch(const std::exception& e){Error fault{ErrorCode::Internal,e.what(),std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;return Result<void>::failure(std::move(fault));}systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}
  catch(...){Error fault{ErrorCode::Internal,"Unknown subsystem update exception",std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;return Result<void>::failure(std::move(fault));}systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}
 }
 return Result<void>::success();
}

Result<EngineRuntimeSnapshot> EngineRuntime::capture_snapshot()const{
 std::lock_guard lock(snapshot_mutex_);
 if(state_!=EngineState::Initialized&&state_!=EngineState::Running)
  return Result<EngineRuntimeSnapshot>::failure(ErrorCode::InvalidState,"Snapshots require an initialized or running runtime");
 EngineRuntimeSnapshot snapshot;snapshot.tick_count=tick_count_;snapshot.deterministic=deterministic_mode_;
 snapshot.tick_rate_numerator=tick_rate_numerator_;snapshot.tick_rate_denominator=tick_rate_denominator_;
 snapshot.rng_state=rng_state_;snapshot.fault_policy=fault_policy_;snapshot.faults=faults_;
 snapshot.subsystems.reserve(systems_.size());
 for(std::size_t i=0;i<systems_.size();++i){
  Result<Serialization::Value> state=Result<Serialization::Value>::failure(ErrorCode::Internal,"Subsystem snapshot failed");
  try{state=systems_[i]->capture_state();}catch(const std::exception& e){return Result<EngineRuntimeSnapshot>::failure(ErrorCode::Internal,e.what(),std::string(systems_[i]->name()));}catch(...){return Result<EngineRuntimeSnapshot>::failure(ErrorCode::Internal,"Unknown subsystem snapshot exception",std::string(systems_[i]->name()));}
  if(!state)return Result<EngineRuntimeSnapshot>::failure(state.error());
  snapshot.subsystems.push_back({std::string(systems_[i]->name()),health_[i],std::move(state.value())});
 }
 return Result<EngineRuntimeSnapshot>::success(std::move(snapshot));
}
Result<void> EngineRuntime::restore_snapshot(const EngineRuntimeSnapshot& snapshot){
 std::lock_guard lock(snapshot_mutex_);
 if(state_!=EngineState::Initialized||tick_count_!=0)
  return Result<void>::failure(ErrorCode::InvalidState,"Restore is allowed only after initialization and before the first tick");
 if(snapshot.version!=EngineRuntimeSnapshot::CurrentVersion||snapshot.tick_rate_numerator==0||snapshot.tick_rate_denominator==0||
    snapshot.subsystems.size()!=systems_.size()||snapshot.faults.size()>256||
    static_cast<unsigned>(snapshot.fault_policy)>static_cast<unsigned>(FaultIsolationPolicy::QuarantineSubsystem))
  return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot metadata or subsystem count is incompatible");
 for(const auto& fault:snapshot.faults){if(fault.subsystem.size()>128||fault.error.message.size()>4096||fault.error.context.size()>4096||static_cast<unsigned>(fault.error.code)>static_cast<unsigned>(ErrorCode::Internal))return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot contains an invalid fault record");}
 const double delta=static_cast<double>(snapshot.tick_rate_denominator)/static_cast<double>(snapshot.tick_rate_numerator);
 if(snapshot.deterministic&&(!(delta>0.0)||!std::isfinite(delta)))
  return Result<void>::failure(ErrorCode::CorruptData,"Snapshot contains an invalid fixed timestep");
 std::vector<Serialization::Value> rollback;rollback.reserve(systems_.size());
 for(std::size_t i=0;i<systems_.size();++i){
  const auto& entry=snapshot.subsystems[i];
  if(entry.name!=systems_[i]->name()||(entry.health!=SubsystemHealth::Initialized&&entry.health!=SubsystemHealth::Quarantined))
   return Result<void>::failure(ErrorCode::InvalidArgument,"Snapshot subsystem identity or health does not match runtime",entry.name);
  Result<void> valid=Result<void>::success();
  Result<Serialization::Value> previous=Result<Serialization::Value>::failure(ErrorCode::Internal,"Subsystem rollback capture failed");
  try{valid=systems_[i]->validate_restore_state(entry.state);if(!valid)return valid;previous=systems_[i]->capture_state();}
  catch(const std::exception& e){return Result<void>::failure(ErrorCode::Internal,e.what(),entry.name);}
  catch(...){return Result<void>::failure(ErrorCode::Internal,"Unknown exception while validating snapshot",entry.name);}
  if(!previous)return Result<void>::failure(previous.error());
  rollback.push_back(std::move(previous.value()));
 }
 std::size_t applied=0;
 for(;applied<systems_.size();++applied){
  Result<void> restored=Result<void>::failure(ErrorCode::Internal,"Subsystem restore failed");
  try{restored=systems_[applied]->restore_state(snapshot.subsystems[applied].state);}
  catch(const std::exception& e){restored=Result<void>::failure(ErrorCode::Internal,e.what(),snapshot.subsystems[applied].name);}
  catch(...){restored=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem restore exception",snapshot.subsystems[applied].name);}
  if(!restored){
   bool rollback_ok=true;
   while(applied>0){--applied;try{if(!systems_[applied]->restore_state(rollback[applied]))rollback_ok=false;}catch(...){rollback_ok=false;}}
   if(!rollback_ok)return Result<void>::failure(ErrorCode::Internal,"Snapshot restore failed and subsystem rollback was incomplete",restored.error().message);
   return restored;
  }
 }
 for(std::size_t i=0;i<systems_.size();++i){
  if(snapshot.subsystems[i].health==SubsystemHealth::Quarantined){systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}
  else health_[i]=SubsystemHealth::Initialized;
 }
 tick_count_=snapshot.tick_count;deterministic_mode_=snapshot.deterministic;
 tick_rate_numerator_=snapshot.tick_rate_numerator;tick_rate_denominator_=snapshot.tick_rate_denominator;
 fixed_delta_=delta;rng_state_=snapshot.rng_state;fault_policy_=snapshot.fault_policy;faults_=snapshot.faults;
 return Result<void>::success();
}

void EngineRuntime::shutdown()noexcept{std::lock_guard snapshot_lock(snapshot_mutex_);if(state_==EngineState::Created||state_==EngineState::Stopped)return;state_=EngineState::Stopping;while(initialized_count_){const auto i=--initialized_count_;if(health_[i]==SubsystemHealth::Initialized)systems_[i]->shutdown();health_[i]=SubsystemHealth::Stopped;}advanced_events_.stop();if(workers_){workers_->shutdown();workers_.reset();}state_=EngineState::Stopped;}
}
