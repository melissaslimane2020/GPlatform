#include "GPlatform/Subsystems/Diagnostics.hpp"
#include "GPlatform/Subsystems/Utilities.hpp"
#include <algorithm>
#include <charconv>
#include <exception>
namespace GPlatform::Subsystems {
namespace { SubsystemError err(ErrorCode c,std::string m,const SubsystemId&i=SubsystemId{}){return{c,std::move(m),i.value};} }
void SubsystemDiagnostics::Record(const SubsystemId&i,const SubsystemError&e){std::lock_guard l(mutex_);failures_.push_back({i,e,++sequence_});}std::vector<SubsystemFailure>SubsystemDiagnostics::Failures()const{std::lock_guard l(mutex_);return failures_;}void SubsystemDiagnostics::Clear(){std::lock_guard l(mutex_);failures_.clear();sequence_=0;}
void SubsystemMetrics::Add(const SubsystemId&i,std::chrono::nanoseconds a,std::chrono::nanoseconds b,std::chrono::nanoseconds c,std::chrono::nanoseconds d,bool f){std::lock_guard l(mutex_);auto&m=metrics_[i];m.id=i;m.initialize_time+=a;m.start_time+=b;m.stop_time+=c;m.shutdown_time+=d;if(f)++m.failures;}std::vector<SubsystemMetric>SubsystemMetrics::Snapshot()const{std::lock_guard l(mutex_);std::vector<SubsystemMetric>v;for(auto&[_,m]:metrics_)v.push_back(m);return v;}
std::vector<SubsystemSnapshot>SubsystemSnapshotStore::Capture(const SubsystemRegistry&r,const std::map<SubsystemId,LifecycleState>&s){std::vector<SubsystemSnapshot>v;for(auto&d:r.Snapshot()){auto i=s.find(d.id);v.push_back({d.id,d.version,i==s.end()?LifecycleState::Registered:i->second});}return v;}
std::vector<SubsystemError> RollbackManager::Rollback(const SubsystemRegistry&r,const StartupTransaction&t){
 std::vector<SubsystemError> failures;
 for(auto i=t.Completed().rbegin();i!=t.Completed().rend();++i)if(auto d=r.Find(*i)){
  try{
   if(d->lifecycle.stop_result){auto result=d->lifecycle.stop_result();if(!result)failures.push_back(result.Error());}
   else if(d->lifecycle.stop)d->lifecycle.stop();
  }catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Rollback stop failed: ")+e.what(),*i));}
   catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Rollback stop callback threw",*i));}
  try{
   if(d->lifecycle.shutdown_result){auto result=d->lifecycle.shutdown_result();if(!result)failures.push_back(result.Error());}
   else if(d->lifecycle.shutdown)d->lifecycle.shutdown();
  }catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Rollback shutdown failed: ")+e.what(),*i));}
   catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Rollback shutdown callback threw",*i));}
 }
 return failures;
}
std::vector<SubsystemError> ShutdownCoordinator::Shutdown(const SubsystemRegistry&r,const std::vector<SubsystemId>&order,std::map<SubsystemId,LifecycleState>&states){
 std::vector<SubsystemError> failures;
 for(const auto&id:order)if(auto descriptor=r.Find(id)){
  bool failed=false;auto state=states.find(id);if(state!=states.end()&&IsValidLifecycleTransition(state->second,LifecycleState::Stopping))state->second=LifecycleState::Stopping;
  try{
   if(descriptor->lifecycle.stop_result){auto result=descriptor->lifecycle.stop_result();if(!result){failures.push_back(result.Error());failed=true;}}
   else if(descriptor->lifecycle.stop)descriptor->lifecycle.stop();
  }catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Shutdown stop failed: ")+e.what(),id));failed=true;}
   catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Shutdown stop callback threw",id));failed=true;}
  try{
   if(descriptor->lifecycle.shutdown_result){auto result=descriptor->lifecycle.shutdown_result();if(!result){failures.push_back(result.Error());failed=true;}}
   else if(descriptor->lifecycle.shutdown)descriptor->lifecycle.shutdown();
  }catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Shutdown cleanup failed: ")+e.what(),id));failed=true;}
   catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Shutdown cleanup callback threw",id));failed=true;}
  states[id]=failed?LifecycleState::Failed:LifecycleState::Stopped;
 }
 return failures;
}
Result<void>SubsystemRecovery::Quarantine(const SubsystemId&i,std::map<SubsystemId,LifecycleState>&s){auto f=s.find(i);if(f==s.end())return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown subsystem",i));if(!IsValidLifecycleTransition(f->second,LifecycleState::Quarantined))return Result<void>::Failure(err(ErrorCode::InvalidState,"Lifecycle state cannot be quarantined",i));f->second=LifecycleState::Quarantined;return Result<void>::Success();}Result<void>SubsystemRecovery::Reset(const SubsystemId&i,std::map<SubsystemId,LifecycleState>&s){auto f=s.find(i);if(f==s.end())return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown subsystem",i));if(!IsValidLifecycleTransition(f->second,LifecycleState::Registered))return Result<void>::Failure(err(ErrorCode::InvalidState,"Subsystem is not recoverable",i));f->second=LifecycleState::Registered;return Result<void>::Success();}
void SubsystemConfiguration::Set(std::string k,std::string v){values_[std::move(k)]=std::move(v);}std::optional<std::string>SubsystemConfiguration::Get(std::string_view k)const{auto i=values_.find(std::string(k));return i==values_.end()?std::nullopt:std::optional<std::string>(i->second);}
std::vector<SubsystemDescriptor>SubsystemQuery::ByPlatform(const SubsystemRegistry&r,std::string_view p,const std::set<std::string>&c){auto v=r.Snapshot();std::erase_if(v,[&](auto&d){return!d.platform.Allows(p,c);});return v;}
Result<void>SubsystemFactory::Register(std::string k,Creator c){if(k.empty()||!c||creators_.contains(k))return Result<void>::Failure(err(ErrorCode::InvalidArgument,"Invalid or duplicate factory key"));creators_.emplace(std::move(k),std::move(c));return Result<void>::Success();}Result<SubsystemDescriptor>SubsystemFactory::Create(std::string_view k)const{auto i=creators_.find(std::string(k));if(i==creators_.end())return Result<SubsystemDescriptor>::Failure(err(ErrorCode::NotFound,"Factory key missing"));try{return i->second();}catch(...){return Result<SubsystemDescriptor>::Failure(err(ErrorCode::CallbackFailed,"Factory threw"));}}
bool SubsystemHandle::Valid()const{return registry_&&registry_->Find(id_).has_value();}std::optional<SubsystemDescriptor>SubsystemHandle::Get()const{return registry_?registry_->Find(id_):std::nullopt;}
}
