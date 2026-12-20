#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <random>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "SourceReference.hpp"

namespace GPlatform::DependencyGraph {
enum class ErrorCode { InvalidArgument, AlreadyExists, NotFound, DanglingReference, ConstraintViolation, CycleDetected, RevisionConflict, InvalidState };
struct Error { ErrorCode code{ErrorCode::InvalidArgument}; std::string message, subject; std::vector<std::string> related; };
template<class T> class Result {
 std::optional<T> value_; std::optional<Error> error_;
public:
 static Result Success(T v){Result r;r.value_=std::move(v);return r;}
 static Result Failure(Error e){Result r;r.error_=std::move(e);return r;}
 explicit operator bool()const noexcept{return value_.has_value();}
 T& Value(){return value_.value();} const T& Value()const{return value_.value();}
 const Error& Failure()const{return error_.value();}
};
template<> class Result<void> {
 bool ok_{true}; std::optional<Error> error_;
public:
 static Result Success(){return{};} static Result Failure(Error e){Result r;r.ok_=false;r.error_=std::move(e);return r;}
 explicit operator bool()const noexcept{return ok_;} const Error& Failure()const{return error_.value();}
};
enum class EdgeType { Requires, Uses, BuildsOn, LoadsAfter, InitializesAfter, References, Contains, ConflictsWith, Provides, OptionalRequires, Replaces };
enum class ConstraintType { RequiresFeature, PlatformEquals, ArchitectureEquals, BuildConfigurationEquals, ProjectEquals, RuntimeEnvironmentEquals, RequiresCapability, PropertyEquals, VersionAtLeast, VersionAtMost, RequiresNode, ConflictsWithNode };
using Source = SourceReference;
struct ConstraintScope {std::string project,platform,architecture,build_configuration,runtime_environment;std::set<std::string> features;};
struct Constraint {std::string id;ConstraintType type{ConstraintType::RequiresFeature};std::string expected,target_node,explanation;ConstraintScope scope;std::string property_key;};
struct Node {std::string id,kind,label,version;Source source;std::map<std::string,std::string> properties;std::vector<Constraint> constraints;};
struct Edge {std::string id,from,to;EdgeType type{EdgeType::Requires};Source source;std::string reason;std::map<std::string,std::string> properties;std::vector<Constraint> constraints;};
struct Context {std::string project,platform,architecture,build_configuration,runtime_environment;std::set<std::string> features;std::map<std::string,std::string> properties;std::set<std::string> capabilities;};

namespace detail {
inline Error MakeError(ErrorCode c,std::string m,std::string s={},std::vector<std::string> related={}){return{c,std::move(m),std::move(s),std::move(related)};}
inline std::string NewStoreIdentity(){static std::atomic<std::uint64_t> sequence{0};std::random_device random;const auto entropy=(static_cast<std::uint64_t>(random())<<32)^random();const auto tick=static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());return std::to_string(entropy)+"-"+std::to_string(tick)+"-"+std::to_string(sequence.fetch_add(1,std::memory_order_relaxed));}
inline bool ValidId(const std::string& s){return !s.empty()&&s.size()<=256;}
inline bool ValidSource(const Source& s){if(s.Empty())return true;if(!s.CompleteIdentity())return false;if(s.trust==SourceTrust::Revoked||s.status==SourceStatus::Invalidated)return false;if((s.trust==SourceTrust::Verified||s.trust==SourceTrust::Trusted)&&!s.Verifiable())return false;return true;}
inline bool Active(const ConstraintScope& s,const Context& c){if(!s.project.empty()&&s.project!=c.project)return false;if(!s.platform.empty()&&s.platform!=c.platform)return false;if(!s.architecture.empty()&&s.architecture!=c.architecture)return false;if(!s.build_configuration.empty()&&s.build_configuration!=c.build_configuration)return false;if(!s.runtime_environment.empty()&&s.runtime_environment!=c.runtime_environment)return false;for(const auto& f:s.features)if(!c.features.contains(f))return false;return true;}
inline bool Orders(EdgeType t){return t==EdgeType::Requires||t==EdgeType::OptionalRequires||t==EdgeType::BuildsOn||t==EdgeType::LoadsAfter||t==EdgeType::InitializesAfter;}
struct ParsedVersion {std::array<std::uint64_t,3> core{};std::vector<std::string> prerelease;};
inline std::optional<ParsedVersion> Version(const std::string& input){
 if(input.empty())return{};auto plus=input.find('+');if(plus!=std::string::npos&&input.find('+',plus+1)!=std::string::npos)return{};auto withoutBuild=input.substr(0,plus);auto dash=withoutBuild.find('-');auto coreText=withoutBuild.substr(0,dash);ParsedVersion parsed;
 std::size_t begin=0;for(std::size_t i=0;i<3;++i){auto end=coreText.find('.',begin);if((i<2&&end==std::string::npos)||(i==2&&end!=std::string::npos))return{};auto token=coreText.substr(begin,end==std::string::npos?coreText.size()-begin:end-begin);if(token.empty()||(token.size()>1&&token.front()=='0'))return{};auto result=std::from_chars(token.data(),token.data()+token.size(),parsed.core[i]);if(result.ec!=std::errc{}||result.ptr!=token.data()+token.size())return{};begin=end==std::string::npos?coreText.size():end+1;}
 if(dash!=std::string::npos){auto value=withoutBuild.substr(dash+1);if(value.empty())return{};std::size_t at=0;while(at<=value.size()){auto end=value.find('.',at);auto part=value.substr(at,end==std::string::npos?value.size()-at:end-at);if(part.empty()||(part.size()>1&&part.front()=='0'&&std::all_of(part.begin(),part.end(),[](unsigned char ch){return std::isdigit(ch)!=0;})))return{};if(!std::all_of(part.begin(),part.end(),[](unsigned char ch){return std::isalnum(ch)||ch=='-';}))return{};parsed.prerelease.push_back(part);if(end==std::string::npos)break;at=end+1;}}
 if(plus!=std::string::npos){auto metadata=input.substr(plus+1);if(metadata.empty())return{};std::size_t at=0;while(at<=metadata.size()){auto end=metadata.find('.',at);auto part=metadata.substr(at,end==std::string::npos?metadata.size()-at:end-at);if(part.empty()||!std::all_of(part.begin(),part.end(),[](unsigned char ch){return std::isalnum(ch)||ch=='-';}))return{};if(end==std::string::npos)break;at=end+1;}}
 return parsed;
}
inline int CompareVersion(const std::string&a,const std::string&b){
 auto x=Version(a),y=Version(b);if(!x||!y)return 2;if(x->core!=y->core)return x->core<y->core?-1:1;
 if(x->prerelease.empty()!=y->prerelease.empty())return x->prerelease.empty()?1:-1;
 for(std::size_t i=0;i<(std::min)(x->prerelease.size(),y->prerelease.size());++i){const auto& l=x->prerelease[i];const auto& r=y->prerelease[i];const bool ln=std::all_of(l.begin(),l.end(),[](unsigned char ch){return std::isdigit(ch)!=0;});const bool rn=std::all_of(r.begin(),r.end(),[](unsigned char ch){return std::isdigit(ch)!=0;});if(ln&&rn){if(l.size()!=r.size())return l.size()<r.size()?-1:1;if(l!=r)return l<r?-1:1;}else if(ln!=rn)return ln?-1:1;else if(l!=r)return l<r?-1:1;}
 return x->prerelease.size()==y->prerelease.size()?0:(x->prerelease.size()<y->prerelease.size()?-1:1);
}
inline Result<void> Validate(const Context& c,const std::map<std::string,Node>& nodes,const std::map<std::string,Edge>& edges){
 for(const auto&[id,n]:nodes){
  if(!ValidId(id)||id!=n.id||n.kind.empty())return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node ID and kind must be valid",id));
  if(!ValidSource(n.source))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node provenance is incomplete, revoked, or invalidated",id));
  std::set<std::string> ids;
  for(const auto&x:n.constraints){
   if(!ValidId(x.id)||!ids.insert(x.id).second)return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Constraint IDs must be unique and valid",id));
   if(!Active(x.scope,c))continue;
   switch(x.type){
   case ConstraintType::RequiresFeature:if(x.expected.empty()||!c.features.contains(x.expected))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Required feature is disabled: "+x.expected,id));break;
   case ConstraintType::PlatformEquals:if(c.platform!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Platform constraint failed",id));break;
   case ConstraintType::ArchitectureEquals:if(c.architecture!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Architecture constraint failed",id));break;
   case ConstraintType::BuildConfigurationEquals:if(c.build_configuration!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Build configuration constraint failed",id));break;
   case ConstraintType::ProjectEquals:if(c.project!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Project constraint failed",id));break;
   case ConstraintType::RuntimeEnvironmentEquals:if(c.runtime_environment!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Runtime environment constraint failed",id));break;
   case ConstraintType::RequiresCapability:if(x.expected.empty()||!c.capabilities.contains(x.expected))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Required capability is unavailable: "+x.expected,id));break;
   case ConstraintType::PropertyEquals:{auto i=c.properties.find(x.property_key);if(x.property_key.empty()||i==c.properties.end()||i->second!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Context property constraint failed: "+x.property_key,id));break;}
   case ConstraintType::VersionAtLeast:case ConstraintType::VersionAtMost:{int cmp=CompareVersion(n.version,x.expected);if(cmp==2||(x.type==ConstraintType::VersionAtLeast&&cmp<0)||(x.type==ConstraintType::VersionAtMost&&cmp>0))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Version constraint failed",id));break;}
   case ConstraintType::RequiresNode:if(!nodes.contains(x.target_node))return Result<void>::Failure(MakeError(ErrorCode::DanglingReference,"Required node missing: "+x.target_node,id));break;
   case ConstraintType::ConflictsWithNode:if(nodes.contains(x.target_node))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Conflicting node exists: "+x.target_node,id));break;
   }
  }
 }
 std::map<std::string,std::vector<std::string>> adj;std::map<std::string,std::size_t> degree;for(const auto&[id,_]:nodes)degree[id]=0;
 for(const auto&[id,e]:edges){
  if(!ValidId(id)||id!=e.id||!ValidId(e.from)||!ValidId(e.to))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge identity and endpoints must be valid",id));
  if(!ValidSource(e.source))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge provenance is incomplete, revoked, or invalidated",id));
  if(!nodes.contains(e.from)||!nodes.contains(e.to))return Result<void>::Failure(MakeError(ErrorCode::DanglingReference,"Edge endpoint is missing",id));
  if(e.from==e.to&&Orders(e.type))return Result<void>::Failure(MakeError(ErrorCode::CycleDetected,"Ordering self-cycle at node: "+e.from,e.from,{id}));
  if(Orders(e.type)){adj[e.from].push_back(e.to);++degree[e.to];}
  // ConflictsWith is declarative graph data. Co-selection is rejected by DependencyResolver, not by graph ingestion.
 }
 for(const auto&[id,e]:edges){
  std::set<std::string> constraintIds;
  for(const auto& x:e.constraints){
   if(!ValidId(x.id)||!constraintIds.insert(x.id).second)return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge constraint IDs must be unique and valid",id));
   if(!Active(x.scope,c))continue;
   const auto* target=nodes.contains(e.to)?&nodes.at(e.to):nullptr;
   switch(x.type){
    case ConstraintType::RequiresFeature:if(x.expected.empty()||!c.features.contains(x.expected))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge requires disabled feature: "+x.expected,id));break;
    case ConstraintType::PlatformEquals:if(c.platform!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge platform constraint failed",id));break;
    case ConstraintType::ArchitectureEquals:if(c.architecture!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge architecture constraint failed",id));break;
    case ConstraintType::BuildConfigurationEquals:if(c.build_configuration!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge build configuration constraint failed",id));break;
    case ConstraintType::ProjectEquals:if(c.project!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge project constraint failed",id));break;
    case ConstraintType::RuntimeEnvironmentEquals:if(c.runtime_environment!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge runtime environment constraint failed",id));break;
    case ConstraintType::RequiresCapability:if(x.expected.empty()||!c.capabilities.contains(x.expected))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge requires unavailable capability: "+x.expected,id));break;
    case ConstraintType::PropertyEquals:{auto i=c.properties.find(x.property_key);if(x.property_key.empty()||i==c.properties.end()||i->second!=x.expected)return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge context property constraint failed: "+x.property_key,id));break;}
    case ConstraintType::VersionAtLeast:case ConstraintType::VersionAtMost:{int cmp=target?CompareVersion(target->version,x.expected):2;if(cmp==2||(x.type==ConstraintType::VersionAtLeast&&cmp<0)||(x.type==ConstraintType::VersionAtMost&&cmp>0))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge target version constraint failed",id));break;}
    case ConstraintType::RequiresNode:if(!nodes.contains(x.target_node))return Result<void>::Failure(MakeError(ErrorCode::DanglingReference,"Edge requires missing node: "+x.target_node,id));break;
    case ConstraintType::ConflictsWithNode:if(nodes.contains(x.target_node))return Result<void>::Failure(MakeError(ErrorCode::ConstraintViolation,"Edge conflicts with node: "+x.target_node,id));break;
   }
  }
 }
 std::set<std::string> ready;for(const auto&[id,d]:degree)if(!d)ready.insert(id);std::size_t visited=0;
 while(!ready.empty()){auto id=*ready.begin();ready.erase(ready.begin());++visited;for(const auto&next:adj[id])if(--degree[next]==0)ready.insert(next);}
 if(visited!=nodes.size()){
  std::map<std::string,std::vector<std::pair<std::string,std::string>>> cycleAdj;
  for(const auto&[edgeId,edge]:edges)if(Orders(edge.type))cycleAdj[edge.from].push_back({edge.to,edgeId});
  for(auto&[_,out]:cycleAdj)std::sort(out.begin(),out.end(),[](const auto&a,const auto&b){return a.second<b.second;});
  std::map<std::string,int> color;std::vector<std::string> nodePath,edgePath,cycleNodes,cycleEdges;
  auto findCycle=[&](auto&& self,const std::string& node)->bool{
   color[node]=1;nodePath.push_back(node);
   for(const auto&[next,edgeId]:cycleAdj[node]){
    if(color[next]==0){edgePath.push_back(edgeId);if(self(self,next))return true;edgePath.pop_back();}
    else if(color[next]==1){auto at=std::find(nodePath.begin(),nodePath.end(),next);const auto offset=static_cast<std::size_t>(at-nodePath.begin());cycleNodes.assign(at,nodePath.end());cycleNodes.push_back(next);cycleEdges.assign(edgePath.begin()+static_cast<std::ptrdiff_t>(offset),edgePath.end());cycleEdges.push_back(edgeId);return true;}
   }
   nodePath.pop_back();color[node]=2;return false;
  };
  for(const auto&[id,_]:nodes)if(color[id]==0&&findCycle(findCycle,id))break;
  std::string description;for(std::size_t i=0;i<cycleNodes.size();++i){if(i)description+=" -> ";description+=cycleNodes[i];}
  return Result<void>::Failure(MakeError(ErrorCode::CycleDetected,"Execution-order cycle: "+description,cycleNodes.empty()?std::string{}:cycleNodes.front(),std::move(cycleEdges)));
 }
 return Result<void>::Success();
}
}
class Snapshot final {
 std::string id_;std::uint64_t revision_{};Context context_;std::map<std::string,Node> nodes_;std::map<std::string,Edge> edges_;
 Snapshot(std::string id,std::uint64_t rev,Context c,std::map<std::string,Node> n,std::map<std::string,Edge> e):id_(std::move(id)),revision_(rev),context_(std::move(c)),nodes_(std::move(n)),edges_(std::move(e)){}
 friend class SnapshotStore;
 friend class SnapshotRepository;
public:
 const std::string& Id()const noexcept{return id_;}std::uint64_t Revision()const noexcept{return revision_;}
 const Context& GetContext()const noexcept{return context_;}const auto& Nodes()const noexcept{return nodes_;}const auto& Edges()const noexcept{return edges_;}
 const Node* FindNode(const std::string&id)const noexcept{auto i=nodes_.find(id);return i==nodes_.end()?nullptr:&i->second;}
 const Edge* FindEdge(const std::string&id)const noexcept{auto i=edges_.find(id);return i==edges_.end()?nullptr:&i->second;}
 std::vector<const Edge*> Outgoing(const std::string&id)const{std::vector<const Edge*>v;for(const auto&[_,e]:edges_)if(e.from==id)v.push_back(&e);return v;}
 std::vector<const Edge*> Incoming(const std::string&id)const{std::vector<const Edge*>v;for(const auto&[_,e]:edges_)if(e.to==id)v.push_back(&e);return v;}
};
using SnapshotPtr=std::shared_ptr<const Snapshot>;
struct GraphEvent {
 std::string id,previous_snapshot_id,snapshot_id;
 std::uint64_t revision{},logical_time{};
 Context context;
 Source source;
};
class GraphEventBus final {
 struct Pending {GraphEvent event;std::vector<std::uint64_t> targets;std::set<std::uint64_t> delivered;std::map<std::uint64_t,std::size_t> attempts;};
 struct State {mutable std::mutex mutex;std::map<std::uint64_t,std::function<void(const GraphEvent&)>> callbacks;std::vector<Pending> pending;std::vector<GraphEvent> history;std::uint64_t next_id{1};};
 std::shared_ptr<State> state_{std::make_shared<State>()};
 std::mutex dispatch_mutex_;
public:
 class Subscription {
  std::weak_ptr<State> state_;std::uint64_t id_{};
  Subscription(std::weak_ptr<State> state,std::uint64_t id):state_(std::move(state)),id_(id){}
  friend class GraphEventBus;
 public:
  Subscription()=default;Subscription(const Subscription&)=delete;Subscription& operator=(const Subscription&)=delete;
  Subscription(Subscription&& other)noexcept:state_(std::move(other.state_)),id_(std::exchange(other.id_,0)){}
  Subscription& operator=(Subscription&& other)noexcept{if(this!=&other){Reset();state_=std::move(other.state_);id_=std::exchange(other.id_,0);}return *this;}
  ~Subscription(){Reset();}
  void Reset()noexcept{if(!id_)return;if(auto state=state_.lock()){std::lock_guard lock(state->mutex);state->callbacks.erase(id_);}id_=0;state_.reset();}
  explicit operator bool()const noexcept{return id_!=0&&!state_.expired();}
 };
 Subscription Subscribe(std::function<void(const GraphEvent&)> callback){if(!callback)return{};std::lock_guard lock(state_->mutex);const auto id=state_->next_id++;state_->callbacks.emplace(id,std::move(callback));return Subscription{state_,id};}
 void Publish(GraphEvent event){std::lock_guard lock(state_->mutex);if(std::any_of(state_->history.begin(),state_->history.end(),[&](const auto& old){return old.id==event.id;}))return;state_->history.push_back(event);Pending pending;pending.event=std::move(event);for(const auto&[id,_]:state_->callbacks)pending.targets.push_back(id);if(!pending.targets.empty())state_->pending.push_back(std::move(pending));}
 std::size_t DispatchPending(std::size_t maximum_events=64){
  std::lock_guard dispatchLock(dispatch_mutex_);std::vector<std::pair<GraphEvent,std::vector<std::uint64_t>>> work;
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
 std::size_t PendingCount()const{std::lock_guard lock(state_->mutex);return state_->pending.size();}
 std::vector<GraphEvent> History()const{std::lock_guard lock(state_->mutex);return state_->history;}
};
class Transaction;
class SnapshotStore final {
 mutable std::mutex mutex_;std::string store_id_;SnapshotPtr current_;GraphEventBus events_;
 Result<SnapshotPtr> Publish(const SnapshotPtr&,Context,std::map<std::string,Node>,std::map<std::string,Edge>);
 friend class Transaction;
public:
 SnapshotStore():store_id_(detail::NewStoreIdentity()),current_(std::shared_ptr<const Snapshot>(new Snapshot("graph-"+store_id_+"-0",0,{}, {}, {}))){}
 SnapshotStore(const SnapshotStore&)=delete;SnapshotStore&operator=(const SnapshotStore&)=delete;
 SnapshotPtr Current()const{std::lock_guard l(mutex_);return current_;}
 const std::string& StoreId()const noexcept{return store_id_;}
 GraphEventBus& Events()noexcept{return events_;}const GraphEventBus& Events()const noexcept{return events_;}
 Transaction BeginTransaction();
};
class Transaction final {
 SnapshotStore* store_{};SnapshotPtr base_;Context context_;std::map<std::string,Node> nodes_;std::map<std::string,Edge> edges_;bool finished_{};
 Transaction(SnapshotStore&s,SnapshotPtr b):store_(&s),base_(std::move(b)),context_(base_->GetContext()),nodes_(base_->Nodes()),edges_(base_->Edges()){}
 friend class SnapshotStore;
public:
 Transaction(const Transaction&)=delete;Transaction&operator=(const Transaction&)=delete;
 Transaction(Transaction&&o)noexcept:store_(std::exchange(o.store_,nullptr)),base_(std::move(o.base_)),context_(std::move(o.context_)),nodes_(std::move(o.nodes_)),edges_(std::move(o.edges_)),finished_(std::exchange(o.finished_,true)){}
 Transaction&operator=(Transaction&&o)noexcept{if(this!=&o){Rollback();store_=std::exchange(o.store_,nullptr);base_=std::move(o.base_);context_=std::move(o.context_);nodes_=std::move(o.nodes_);edges_=std::move(o.edges_);finished_=std::exchange(o.finished_,true);}return *this;}
 bool IsOpen()const noexcept{return store_&&!finished_;}std::uint64_t BaseRevision()const noexcept{return base_?base_->Revision():0;}
 Result<void> SetContext(Context c){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));context_=std::move(c);return Result<void>::Success();}
 Result<void> AddNode(Node n){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));if(!detail::ValidId(n.id)||n.kind.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Node ID and kind required",n.id));auto id=n.id;if(!nodes_.emplace(id,std::move(n)).second)return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Node exists",id));return Result<void>::Success();}
 Result<void> UpdateNode(Node n){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=nodes_.find(n.id);if(i==nodes_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",n.id));if(n.kind.empty())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Node kind required",n.id));i->second=std::move(n);return Result<void>::Success();}
 Result<void> RemoveNode(const std::string&id){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));if(!nodes_.erase(id))return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));std::erase_if(edges_,[&](const auto&p){return p.second.from==id||p.second.to==id;});return Result<void>::Success();}
 Result<void> AddEdge(Edge e){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));if(!detail::ValidId(e.id)||!detail::ValidId(e.from)||!detail::ValidId(e.to))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Edge ID and endpoints required",e.id));auto id=e.id;if(!edges_.emplace(id,std::move(e)).second)return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Edge exists",id));return Result<void>::Success();}
 Result<void> UpdateEdge(Edge e){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=edges_.find(e.id);if(i==edges_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Edge not found",e.id));if(!detail::ValidId(e.id)||!detail::ValidId(e.from)||!detail::ValidId(e.to))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Edge identity and endpoints must be valid",e.id));i->second=std::move(e);return Result<void>::Success();}
 Result<void> AddEdgeConstraint(const std::string&edgeId,Constraint c){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=edges_.find(edgeId);if(i==edges_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Constraint edge missing",edgeId));if(!detail::ValidId(c.id))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Constraint ID required",edgeId));if(std::any_of(i->second.constraints.begin(),i->second.constraints.end(),[&](const auto&x){return x.id==c.id;}))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Constraint exists",c.id));i->second.constraints.push_back(std::move(c));return Result<void>::Success();}
 Result<void> RemoveEdgeConstraint(const std::string&edgeId,const std::string&constraintId){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=edges_.find(edgeId);if(i==edges_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Edge not found",edgeId));auto count=i->second.constraints.size();std::erase_if(i->second.constraints,[&](const auto&x){return x.id==constraintId;});if(count==i->second.constraints.size())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Constraint not found",constraintId));return Result<void>::Success();}
 Result<void> RemoveEdge(const std::string&id){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));if(!edges_.erase(id))return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Edge not found",id));return Result<void>::Success();}
 Result<void> AddConstraint(const std::string&node,Constraint c){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=nodes_.find(node);if(i==nodes_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Constraint owner missing",node));if(!detail::ValidId(c.id))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Constraint ID required",node));if(std::any_of(i->second.constraints.begin(),i->second.constraints.end(),[&](const auto&x){return x.id==c.id;}))return Result<void>::Failure(detail::MakeError(ErrorCode::AlreadyExists,"Constraint exists",c.id));i->second.constraints.push_back(std::move(c));return Result<void>::Success();}
 Result<void> RemoveConstraint(const std::string&node,const std::string&id){if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto i=nodes_.find(node);if(i==nodes_.end())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",node));auto count=i->second.constraints.size();std::erase_if(i->second.constraints,[&](const auto&x){return x.id==id;});if(count==i->second.constraints.size())return Result<void>::Failure(detail::MakeError(ErrorCode::NotFound,"Constraint not found",id));return Result<void>::Success();}
 Result<SnapshotPtr> Commit(){if(!IsOpen())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));auto r=store_->Publish(base_,context_,nodes_,edges_);if(r||r.Failure().code==ErrorCode::RevisionConflict){finished_=true;store_=nullptr;}return r;}
 void Rollback()noexcept{if(finished_)return;nodes_.clear();edges_.clear();finished_=true;store_=nullptr;}
};
inline Result<SnapshotPtr> SnapshotStore::Publish(const SnapshotPtr&base,Context c,std::map<std::string,Node>n,std::map<std::string,Edge>e){
 auto valid=detail::Validate(c,n,e);if(!valid)return Result<SnapshotPtr>::Failure(valid.Failure());SnapshotPtr previous,next;
 {std::lock_guard l(mutex_);if(!base||current_.get()!=base.get()||current_->Revision()!=base->Revision())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::RevisionConflict,"Graph changed since transaction began"));previous=current_;auto rev=current_->Revision()+1;next=std::shared_ptr<const Snapshot>(new Snapshot("graph-"+store_id_+"-"+std::to_string(rev),rev,std::move(c),std::move(n),std::move(e)));current_=next;}
 GraphEvent event;event.id=next->Id()+":committed";event.previous_snapshot_id=previous->Id();event.snapshot_id=next->Id();event.revision=next->Revision();event.logical_time=next->Revision();event.context=next->GetContext();
 auto sourceChanged=[](const Source& a,const Source& b){return a.system!=b.system||a.record_id!=b.record_id||a.revision!=b.revision||a.fingerprint!=b.fingerprint||a.captured_at_utc!=b.captured_at_utc||a.entity_uri!=b.entity_uri||a.trust!=b.trust||a.status!=b.status;};
 for(const auto&[id,node]:next->Nodes()){const auto* before=previous->FindNode(id);if(!before||before->kind!=node.kind||before->label!=node.label||before->version!=node.version||before->properties!=node.properties||before->constraints.size()!=node.constraints.size()||sourceChanged(before->source,node.source)){event.source=node.source;break;}}
 if(event.source.Empty())for(const auto&[id,node]:previous->Nodes())if(!next->FindNode(id)){event.source=node.source;break;}
 if(event.source.Empty())for(const auto&[id,edge]:next->Edges()){const auto* before=previous->FindEdge(id);if(!before||before->from!=edge.from||before->to!=edge.to||before->type!=edge.type||before->reason!=edge.reason||before->properties!=edge.properties||before->constraints.size()!=edge.constraints.size()||sourceChanged(before->source,edge.source)){event.source=edge.source;break;}}
 if(event.source.Empty())for(const auto&[id,edge]:previous->Edges())if(!next->FindEdge(id)){event.source=edge.source;break;}
 try{events_.Publish(std::move(event));}catch(...){/* Event delivery must never turn an already-published snapshot into a reported commit failure. */}return Result<SnapshotPtr>::Success(std::move(next));
}
inline Transaction SnapshotStore::BeginTransaction(){return Transaction(*this,Current());}
}
