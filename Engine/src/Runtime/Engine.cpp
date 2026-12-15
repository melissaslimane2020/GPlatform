#include "Engine/Runtime/Engine.hpp"
namespace Engine {
EngineRuntime::~EngineRuntime(){shutdown();}
Result<void> EngineRuntime::add_subsystem(std::unique_ptr<ISubsystem> s){if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Subsystem registration is closed");if(!s)return Result<void>::failure(ErrorCode::InvalidArgument,"Null subsystem");for(auto& x:systems_)if(x->name()==s->name())return Result<void>::failure(ErrorCode::AlreadyExists,"Duplicate subsystem",std::string(s->name()));systems_.push_back(std::move(s));return Result<void>::success();}
Result<void> EngineRuntime::initialize(std::size_t n){
 if(state_!=EngineState::Created)return Result<void>::failure(ErrorCode::InvalidState,"Invalid initialize transition");state_=EngineState::Initializing;
 try{workers_=std::make_unique<ThreadPool>(n);}catch(const std::exception& e){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,e.what(),"worker pool creation");}catch(...){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,"Worker pool creation failed");}
 if(!advanced_events_.start()){workers_->shutdown();workers_.reset();state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,"Advanced event dispatcher startup failed");}
 for(auto& s:systems_){Result<void> r=Result<void>::success();try{r=s->initialize();}catch(const std::exception& e){r=Result<void>::failure(ErrorCode::Internal,e.what(),std::string(s->name()));}catch(...){r=Result<void>::failure(ErrorCode::Internal,"Unknown subsystem initialization exception",std::string(s->name()));}if(!r){while(initialized_count_)systems_[--initialized_count_]->shutdown();advanced_events_.stop();workers_->shutdown();workers_.reset();state_=EngineState::Failed;return Result<void>::failure(r.error());}++initialized_count_;}
 state_=EngineState::Initialized;return Result<void>::success();
}
Result<void> EngineRuntime::start(){if(state_!=EngineState::Initialized)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not initialized");clock_.reset();state_=EngineState::Running;return Result<void>::success();}
Result<void> EngineRuntime::tick(){if(state_!=EngineState::Running)return Result<void>::failure(ErrorCode::InvalidState,"Engine is not running");auto dt=clock_.tick();for(auto& s:systems_){try{s->update(dt);}catch(const std::exception& e){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,e.what(),std::string(s->name()));}catch(...){state_=EngineState::Failed;return Result<void>::failure(ErrorCode::Internal,"Unknown subsystem update exception",std::string(s->name()));}}return Result<void>::success();}
void EngineRuntime::shutdown()noexcept{if(state_==EngineState::Created||state_==EngineState::Stopped)return;state_=EngineState::Stopping;while(initialized_count_)systems_[--initialized_count_]->shutdown();advanced_events_.stop();if(workers_){workers_->shutdown();workers_.reset();}state_=EngineState::Stopped;}
}
