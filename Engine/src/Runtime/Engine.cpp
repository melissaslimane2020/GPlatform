#include "Engine/Runtime/Engine.hpp"
#include <exception>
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
 if(state_!=EngineState::Running)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not running");const auto dt=clock_.tick();++tick_count_;
 for(std::size_t i=0;i<systems_.size();++i){if(health_[i]!=SubsystemHealth::Initialized)continue;
  try{systems_[i]->update(dt);}
  catch(const std::exception& e){Error fault{ErrorCode::Internal,e.what(),std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;return Result<void>::failure(std::move(fault));}systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}
  catch(...){Error fault{ErrorCode::Internal,"Unknown subsystem update exception",std::string(systems_[i]->name())};if(faults_.size()<256)faults_.push_back({std::string(systems_[i]->name()),fault,tick_count_});if(fault_policy_==FaultIsolationPolicy::FailFast){state_=EngineState::Failed;return Result<void>::failure(std::move(fault));}systems_[i]->shutdown();health_[i]=SubsystemHealth::Quarantined;}
 }
 return Result<void>::success();
}
void EngineRuntime::shutdown()noexcept{if(state_==EngineState::Created||state_==EngineState::Stopped)return;state_=EngineState::Stopping;while(initialized_count_){const auto i=--initialized_count_;if(health_[i]==SubsystemHealth::Initialized)systems_[i]->shutdown();health_[i]=SubsystemHealth::Stopped;}advanced_events_.stop();if(workers_){workers_->shutdown();workers_.reset();}state_=EngineState::Stopped;}
}
