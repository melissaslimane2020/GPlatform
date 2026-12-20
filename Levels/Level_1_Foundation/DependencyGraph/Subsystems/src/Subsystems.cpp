#include "GPlatform/Subsystems/Subsystems.hpp"
#include <charconv>
#include <exception>
namespace GPlatform::Subsystems{namespace{SubsystemError err(ErrorCode c,std::string m,const SubsystemId&i={}){return{c,std::move(m),i.value};}}
std::optional<SubsystemVersion>SubsystemVersion::Parse(std::string_view s){SubsystemVersion v;std::uint32_t*p[]={&v.major,&v.minor,&v.patch};size_t b=0;for(int n=0;n<3;++n){auto e=s.find('.',b);if((n<2&&e==s.npos)||(n==2&&e!=s.npos))return{};auto t=s.substr(b,e==s.npos?s.size()-b:e-b);if(t.empty())return{};auto r=std::from_chars(t.data(),t.data()+t.size(),*p[n]);if(r.ec!=std::errc{}||r.ptr!=t.data()+t.size())return{};b=e==s.npos?s.size():e+1;}return v;}
std::string SubsystemVersion::ToString()const{return std::to_string(major)+"."+std::to_string(minor)+"."+std::to_string(patch);}
bool SubsystemPlatformConstraints::Allows(std::string_view p,const std::set<std::string>&c)const{return(allowed_platforms.empty()||allowed_platforms.contains(std::string(p)))&&std::all_of(required_capabilities.begin(),required_capabilities.end(),[&](auto&x){return c.contains(x);});}
Result<void>SubsystemRegistry::Register(SubsystemDescriptor d){if(!d.id.valid()||!d.lifecycle.initialize||!d.lifecycle.shutdown)return Result<void>::Failure(err(ErrorCode::InvalidArgument,"Valid ID, initialize and shutdown callbacks are required",d.id));std::lock_guard l(mutex_);if(lifecycle_leases_)return Result<void>::Failure(err(ErrorCode::Busy,"Registry is frozen by an active lifecycle",d.id));if(entries_.contains(d.id))return Result<void>::Failure(err(ErrorCode::AlreadyExists,"Duplicate subsystem",d.id));entries_.emplace(d.id,std::move(d));++revision_;return Result<void>::Success();}
Result<void>SubsystemRegistry::Unregister(const SubsystemId&i){std::lock_guard l(mutex_);if(lifecycle_leases_)return Result<void>::Failure(err(ErrorCode::Busy,"Registry is frozen by an active lifecycle",i));auto f=entries_.find(i);if(f==entries_.end())return Result<void>::Failure(err(ErrorCode::NotFound,"Not registered",i));for(auto&[consumer,d]:entries_)for(auto&x:d.dependencies)if(x.kind==DependencyKind::Required&&x.id==i)return Result<void>::Failure(err(ErrorCode::Busy,"Still required by "+consumer.value,i));entries_.erase(f);++revision_;return Result<void>::Success();}
std::optional<SubsystemDescriptor>SubsystemRegistry::Find(const SubsystemId&i)const{std::lock_guard l(mutex_);auto f=entries_.find(i);return f==entries_.end()?std::nullopt:std::optional<SubsystemDescriptor>(f->second);}
std::vector<SubsystemDescriptor>SubsystemRegistry::Snapshot()const{std::lock_guard l(mutex_);std::vector<SubsystemDescriptor>v;for(auto&[_,d]:entries_)v.push_back(d);return v;}std::pair<std::uint64_t,std::vector<SubsystemDescriptor>>SubsystemRegistry::SnapshotWithRevision()const{std::lock_guard l(mutex_);std::vector<SubsystemDescriptor>v;for(auto&[_,d]:entries_)v.push_back(d);return{revision_,std::move(v)};}std::uint64_t SubsystemRegistry::Revision()const{std::lock_guard l(mutex_);return revision_;}bool SubsystemRegistry::BeginLifecycle(){std::lock_guard l(mutex_);if(lifecycle_leases_!=0)return false;++lifecycle_leases_;return true;}void SubsystemRegistry::EndLifecycle()noexcept{std::lock_guard l(mutex_);if(lifecycle_leases_)--lifecycle_leases_;}std::size_t SubsystemRegistry::Size()const{std::lock_guard l(mutex_);return entries_.size();}Result<void>SubsystemRegistry::Clear(){std::lock_guard l(mutex_);if(lifecycle_leases_)return Result<void>::Failure(err(ErrorCode::Busy,"Registry is frozen by an active lifecycle"));if(!entries_.empty()){entries_.clear();++revision_;}return Result<void>::Success();}
Result<void>SubsystemDependencyGraph::AddNode(const SubsystemId&i){if(!i.valid())return Result<void>::Failure(err(ErrorCode::InvalidArgument,"Invalid ID",i));if(!edges_.emplace(i,std::set<SubsystemId>{}).second)return Result<void>::Failure(err(ErrorCode::AlreadyExists,"Duplicate node",i));return Result<void>::Success();}
Result<void>SubsystemDependencyGraph::AddDependency(const SubsystemId&c,const SubsystemId&p){if(c==p)return Result<void>::Failure(err(ErrorCode::CycleDetected,"Self dependency",c));if(!edges_.contains(c)||!edges_.contains(p))return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown dependency endpoint",c));if(!edges_[c].insert(p).second)return Result<void>::Failure(err(ErrorCode::AlreadyExists,"Duplicate edge",c));auto r=BuildPlan();if(!r){edges_[c].erase(p);return Result<void>::Failure(r.Error());}return Result<void>::Success();}
Result<void>SubsystemDependencyGraph::RemoveNode(const SubsystemId&i){if(!edges_.erase(i))return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown node",i));for(auto&[_,d]:edges_)d.erase(i);return Result<void>::Success();}
Result<std::vector<SubsystemId>>TopologicalSorter::Sort(const SubsystemDependencyGraph&g){std::map<SubsystemId,size_t>deg;std::map<SubsystemId,std::vector<SubsystemId>>users;for(auto&[id,ds]:g.Edges()){deg[id]=ds.size();for(auto&d:ds)users[d].push_back(id);}std::set<SubsystemId>ready;for(auto&[id,n]:deg)if(!n)ready.insert(id);std::vector<SubsystemId>out;while(!ready.empty()){auto id=*ready.begin();ready.erase(ready.begin());out.push_back(id);for(auto&u:users[id])if(--deg[u]==0)ready.insert(u);}if(out.size()!=deg.size())return Result<std::vector<SubsystemId>>::Failure(err(ErrorCode::CycleDetected,"Dependency cycle"));return Result<std::vector<SubsystemId>>::Success(std::move(out));}
Result<DependencyPlan>SubsystemDependencyGraph::BuildPlan()const{
 auto sorted=TopologicalSorter::Sort(*this);if(!sorted)return Result<DependencyPlan>::Failure(sorted.Error());
 DependencyPlan plan;plan.startup_order=sorted.Value();plan.shutdown_order=plan.startup_order;std::reverse(plan.shutdown_order.begin(),plan.shutdown_order.end());
 std::map<SubsystemId,std::size_t> depth;std::map<std::size_t,std::vector<SubsystemId>> waves;
 for(const auto& id:plan.startup_order){std::size_t level=0;auto found=edges_.find(id);if(found!=edges_.end()){auto& reasons=plan.ordering_reasons[id];for(const auto& dependency:found->second){reasons.push_back(dependency);plan.dependents[dependency].push_back(id);level=(std::max)(level,depth[dependency]+1);}}depth[id]=level;waves[level].push_back(id);}
 for(auto&[_,ids]:waves){std::sort(ids.begin(),ids.end());plan.stages.push_back({std::move(ids)});}for(auto&[_,ids]:plan.dependents)std::sort(ids.begin(),ids.end());
 return Result<DependencyPlan>::Success(std::move(plan));
}
Result<void>DependencyValidator::Validate(const std::vector<SubsystemDescriptor>&ds,std::string_view platform,const std::set<std::string>&caps){std::map<SubsystemId,const SubsystemDescriptor*>idx;for(auto&d:ds)if(!d.id.valid()||!idx.emplace(d.id,&d).second)return Result<void>::Failure(err(ErrorCode::AlreadyExists,"Invalid or duplicate ID",d.id));for(auto&d:ds){if(!d.platform.Allows(platform,caps))continue;std::set<SubsystemId>seen;for(auto&x:d.dependencies){if(!x.id.valid()||x.id==d.id||!seen.insert(x.id).second)return Result<void>::Failure(err(ErrorCode::InvalidArgument,"Invalid dependency declaration",d.id));auto f=idx.find(x.id);if(f==idx.end()){if(x.kind==DependencyKind::Optional)continue;return Result<void>::Failure(err(ErrorCode::MissingDependency,"Missing required dependency "+x.id.value,d.id));}if(!f->second->platform.Allows(platform,caps)){if(x.kind==DependencyKind::Optional)continue;return Result<void>::Failure(err(ErrorCode::PlatformMismatch,"Required provider is unavailable on platform: "+x.id.value,d.id));}auto v=f->second->version;if((x.minimum&&v<*x.minimum)||(x.maximum&&v>*x.maximum))return Result<void>::Failure(err(ErrorCode::VersionMismatch,"Version constraint failed: "+x.id.value,d.id));}}return Result<void>::Success();}
Result<SubsystemDependencyGraph>DependencyGraphBuilder::Build(const std::vector<SubsystemDescriptor>&ds){SubsystemDependencyGraph g;std::set<SubsystemId>selected;for(auto&d:ds){auto r=g.AddNode(d.id);if(!r)return Result<SubsystemDependencyGraph>::Failure(r.Error());selected.insert(d.id);}for(auto&d:ds)for(auto&x:d.dependencies)if(selected.contains(x.id)){auto r=g.AddDependency(d.id,x.id);if(!r)return Result<SubsystemDependencyGraph>::Failure(r.Error());}return Result<SubsystemDependencyGraph>::Success(std::move(g));}
Result<DependencyPlan>DependencyResolver::Resolve(const SubsystemRegistry&r,std::string_view p,const std::set<std::string>&c){auto captured=r.SnapshotWithRevision();auto all=std::move(captured.second);auto v=DependencyValidator::Validate(all,p,c);if(!v)return Result<DependencyPlan>::Failure(v.Error());std::vector<SubsystemDescriptor>selected;for(auto&d:all)if(d.platform.Allows(p,c))selected.push_back(d);auto g=DependencyGraphBuilder::Build(selected);if(!g)return Result<DependencyPlan>::Failure(g.Error());auto plan=g.Value().BuildPlan();if(!plan)return plan;plan.Value().registry_revision=captured.first;for(auto&d:selected)for(auto&x:d.dependencies)if(x.kind==DependencyKind::Optional){auto provider=std::find_if(all.begin(),all.end(),[&](const auto&candidate){return candidate.id==x.id;});if(provider==all.end())plan.Value().diagnostics.push_back(d.id.value+": optional dependency absent: "+x.id.value);else if(!provider->platform.Allows(p,c))plan.Value().diagnostics.push_back(d.id.value+": optional dependency unavailable on platform: "+x.id.value);}return plan;}
void SubsystemDiagnostics::Record(const SubsystemId&i,const SubsystemError&e){std::lock_guard l(mutex_);failures_.push_back({i,e,++sequence_});}std::vector<SubsystemFailure>SubsystemDiagnostics::Failures()const{std::lock_guard l(mutex_);return failures_;}void SubsystemDiagnostics::Clear(){std::lock_guard l(mutex_);failures_.clear();sequence_=0;}
void SubsystemMetrics::Add(const SubsystemId&i,std::chrono::nanoseconds a,std::chrono::nanoseconds b,std::chrono::nanoseconds c,std::chrono::nanoseconds d,bool f){std::lock_guard l(mutex_);auto&m=metrics_[i];m.id=i;m.initialize_time+=a;m.start_time+=b;m.stop_time+=c;m.shutdown_time+=d;if(f)++m.failures;}std::vector<SubsystemMetric>SubsystemMetrics::Snapshot()const{std::lock_guard l(mutex_);std::vector<SubsystemMetric>v;for(auto&[_,m]:metrics_)v.push_back(m);return v;}
std::vector<SubsystemSnapshot>SubsystemSnapshotStore::Capture(const SubsystemRegistry&r,const std::map<SubsystemId,LifecycleState>&s){std::vector<SubsystemSnapshot>v;for(auto&d:r.Snapshot()){auto i=s.find(d.id);v.push_back({d.id,d.version,i==s.end()?LifecycleState::Registered:i->second});}return v;}
std::vector<SubsystemError> RollbackManager::Rollback(const SubsystemRegistry&r,const StartupTransaction&t){
 std::vector<SubsystemError> failures;
 for(auto i=t.Completed().rbegin();i!=t.Completed().rend();++i)if(auto d=r.Find(*i)){
  try{if(d->lifecycle.stop)d->lifecycle.stop();}catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Rollback stop failed: ")+e.what(),*i));}catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Rollback stop callback threw",*i));}
  try{d->lifecycle.shutdown();}catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Rollback shutdown failed: ")+e.what(),*i));}catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Rollback shutdown callback threw",*i));}
 }
 return failures;
}
std::vector<SubsystemError> ShutdownCoordinator::Shutdown(const SubsystemRegistry&r,const std::vector<SubsystemId>&order,std::map<SubsystemId,LifecycleState>&states){
 std::vector<SubsystemError> failures;
 for(const auto&id:order)if(auto descriptor=r.Find(id)){
  bool failed=false;
  try{if(descriptor->lifecycle.stop)descriptor->lifecycle.stop();}catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Shutdown stop failed: ")+e.what(),id));failed=true;}catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Shutdown stop callback threw",id));failed=true;}
  try{descriptor->lifecycle.shutdown();}catch(const std::exception&e){failures.push_back(err(ErrorCode::CallbackFailed,std::string("Shutdown cleanup failed: ")+e.what(),id));failed=true;}catch(...){failures.push_back(err(ErrorCode::CallbackFailed,"Shutdown cleanup callback threw",id));failed=true;}
  states[id]=failed?LifecycleState::Failed:LifecycleState::Stopped;
 }
 return failures;
}
Result<void>SubsystemRecovery::Quarantine(const SubsystemId&i,std::map<SubsystemId,LifecycleState>&s){auto f=s.find(i);if(f==s.end())return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown subsystem",i));f->second=LifecycleState::Quarantined;return Result<void>::Success();}Result<void>SubsystemRecovery::Reset(const SubsystemId&i,std::map<SubsystemId,LifecycleState>&s){auto f=s.find(i);if(f==s.end())return Result<void>::Failure(err(ErrorCode::NotFound,"Unknown subsystem",i));if(f->second!=LifecycleState::Failed&&f->second!=LifecycleState::Quarantined)return Result<void>::Failure(err(ErrorCode::InvalidState,"Subsystem is not recoverable",i));f->second=LifecycleState::Registered;return Result<void>::Success();}
LifecycleOrchestrator::~LifecycleOrchestrator() noexcept{if(registry_lease_){try{(void)Shutdown();}catch(...){registry_.EndLifecycle();registry_lease_=false;}}}
void LifecycleOrchestrator::ChangeState(const SubsystemId&i,LifecycleState n){
 auto old=states_[i];if(old==n)return;states_[i]=n;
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
  if(!r){diagnostics_.Record(i,r.Error());QueueFailure({i,r.Error(),0});auto rollbackFailures=RollbackManager::Rollback(registry_,tx);std::set<SubsystemId>rollbackFailedIds;for(const auto&cleanupFailure:rollbackFailures){SubsystemId cleanupId{cleanupFailure.subsystem};rollbackFailedIds.insert(cleanupId);diagnostics_.Record(cleanupId,cleanupFailure);QueueFailure({cleanupId,cleanupFailure,0});}for(auto&done:tx.Completed())ChangeState(done,rollbackFailedIds.contains(done)?LifecycleState::Failed:LifecycleState::Stopped);ChangeState(i,LifecycleState::Failed);registry_.EndLifecycle();registry_lease_=false;return finish(Result<DependencyPlan>::Failure(r.Error()));}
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
   for(auto x=tx.Completed().rbegin();x!=tx.Completed().rend();++x){bool stopped=true;if(auto q=registry_.Find(*x)){try{if(q->lifecycle.stop)q->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,std::string("Rollback stop failed: ")+e.what(),*x);diagnostics_.Record(*x,failure);QueueFailure({*x,failure,0});primary.recovery_failures.push_back(x->value+": "+failure.message);stopped=false;recoveryFailed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Rollback stop callback threw",*x);diagnostics_.Record(*x,failure);QueueFailure({*x,failure,0});primary.recovery_failures.push_back(x->value+": "+failure.message);stopped=false;recoveryFailed=true;}}ChangeState(*x,stopped?LifecycleState::Initialized:LifecycleState::Failed);}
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
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){auto t=std::chrono::steady_clock::now();bool failed=false;try{if(d->lifecycle.stop)d->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}metrics_.Add(i,{},{},std::chrono::steady_clock::now()-t,{},failed);ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Initialized);}
 running_=false;return finish(first?Result<void>::Failure(*first):Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Shutdown(){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(!initialized_&&!registry_lease_)return finish(Result<void>::Success());
 std::optional<SubsystemError>first;
 for(auto&i:plan_.shutdown_order)if(auto d=registry_.Find(i)){bool failed=false;
  if(running_&&d->lifecycle.stop){try{d->lifecycle.stop();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Stop callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}}
  try{d->lifecycle.shutdown();}catch(const std::exception&e){auto failure=err(ErrorCode::CallbackFailed,e.what(),i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}catch(...){auto failure=err(ErrorCode::CallbackFailed,"Shutdown callback threw",i);diagnostics_.Record(i,failure);QueueFailure({i,failure,0});if(!first)first=failure;failed=true;}
  ChangeState(i,failed?LifecycleState::Failed:LifecycleState::Stopped);
 }
 running_=initialized_=false;if(registry_lease_){registry_.EndLifecycle();registry_lease_=false;}
 return finish(first?Result<void>::Failure(*first):Result<void>::Success());
}
Result<void>LifecycleOrchestrator::Recover(const SubsystemId&i){
 std::unique_lock lock(mutex_);auto finish=[&](Result<void> result){lock.unlock();DispatchNotifications();return result;};
 if(running_)return finish(Result<void>::Failure(err(ErrorCode::Busy,"Stop before recovery",i)));
 auto r=SubsystemRecovery::Reset(i,states_);if(r){initialized_=false;ChangeState(i,LifecycleState::Registered);}return finish(r);
}
LifecycleState LifecycleOrchestrator::State(const SubsystemId&i)const{std::lock_guard l(mutex_);auto f=states_.find(i);return f==states_.end()?LifecycleState::Registered:f->second;}
std::vector<SubsystemSnapshot>LifecycleOrchestrator::Snapshot()const{std::lock_guard l(mutex_);return SubsystemSnapshotStore::Capture(registry_,states_);}
void SubsystemConfiguration::Set(std::string k,std::string v){values_[std::move(k)]=std::move(v);}std::optional<std::string>SubsystemConfiguration::Get(std::string_view k)const{auto i=values_.find(std::string(k));return i==values_.end()?std::nullopt:std::optional<std::string>(i->second);}
std::vector<SubsystemDescriptor>SubsystemQuery::ByPlatform(const SubsystemRegistry&r,std::string_view p,const std::set<std::string>&c){auto v=r.Snapshot();std::erase_if(v,[&](auto&d){return!d.platform.Allows(p,c);});return v;}
Result<void>SubsystemFactory::Register(std::string k,Creator c){if(k.empty()||!c||creators_.contains(k))return Result<void>::Failure(err(ErrorCode::InvalidArgument,"Invalid or duplicate factory key"));creators_.emplace(std::move(k),std::move(c));return Result<void>::Success();}Result<SubsystemDescriptor>SubsystemFactory::Create(std::string_view k)const{auto i=creators_.find(std::string(k));if(i==creators_.end())return Result<SubsystemDescriptor>::Failure(err(ErrorCode::NotFound,"Factory key missing"));try{return i->second();}catch(...){return Result<SubsystemDescriptor>::Failure(err(ErrorCode::CallbackFailed,"Factory threw"));}}
bool SubsystemHandle::Valid()const{return registry_&&registry_->Find(id_).has_value();}std::optional<SubsystemDescriptor>SubsystemHandle::Get()const{return registry_?registry_->Find(id_):std::nullopt;}
}
