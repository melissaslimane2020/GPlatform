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
#include "SourceTrust.hpp"
#include "Diagnostic.hpp"
#include "GraphIndexes.hpp"

namespace GPlatform::DependencyGraph {
enum class ErrorCode { InvalidArgument, AlreadyExists, NotFound, DanglingReference, ConstraintViolation, CycleDetected, RevisionConflict, InvalidState, Cancelled, Timeout, ResourceLimitExceeded, PermissionDenied };
struct Error { ErrorCode code{ErrorCode::InvalidArgument}; std::string message, subject; std::vector<std::string> related; std::vector<Diagnostic> diagnostics; };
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
inline Error MakeError(ErrorCode c,std::string m,std::string s={},std::vector<std::string> related={}){
 Error error;error.code=c;error.message=std::move(m);error.subject=std::move(s);error.related=std::move(related);
 Diagnostic diagnostic;diagnostic.code="dependency-graph.error."+std::to_string(static_cast<unsigned>(c));diagnostic.id=Diagnostic::StableId(diagnostic.code,error.subject);diagnostic.message=error.message;diagnostic.subject_id=error.subject;diagnostic.evidence_ids=error.related;diagnostic.severity=DiagnosticSeverity::Error;error.diagnostics.push_back(std::move(diagnostic));return error;
}
inline bool ValidId(const std::string& s);
inline bool ValidScope(const ConstraintScope& scope);
inline bool ValidContext(const Context& context);
inline bool ValidMetadata(const std::map<std::string,std::string>& properties){
 for(const auto&[key,value]:properties){
  if(!ValidId(key)||key.size()>256||std::any_of(key.begin(),key.end(),[](unsigned char ch){return std::isspace(ch)!=0;})||value.size()>16384)return false;
  if(std::any_of(value.begin(),value.end(),[](unsigned char ch){return std::iscntrl(ch)!=0;}))return false;
 }
 return true;
}
inline bool ValidScope(const ConstraintScope& scope){
 const auto valid=[](const std::string& value){return value.empty()||ValidId(value);};
 if(!valid(scope.project)||!valid(scope.platform)||!valid(scope.architecture)||!valid(scope.build_configuration)||!valid(scope.runtime_environment))return false;
 return std::all_of(scope.features.begin(),scope.features.end(),[](const auto& value){return ValidId(value);});
}
inline bool ValidContext(const Context& context){
 const auto valid=[](const std::string& value){return value.empty()||ValidId(value);};
 if(!valid(context.project)||!valid(context.platform)||!valid(context.architecture)||!valid(context.build_configuration)||!valid(context.runtime_environment))return false;
 if(!ValidMetadata(context.properties))return false;
 return std::all_of(context.features.begin(),context.features.end(),[](const auto& value){return ValidId(value);})&&std::all_of(context.capabilities.begin(),context.capabilities.end(),[](const auto& value){return ValidId(value);});
}
inline bool ValidConstraintShape(const Constraint& constraint){
 if(static_cast<unsigned>(constraint.type)>static_cast<unsigned>(ConstraintType::ConflictsWithNode)||constraint.expected.size()>4096||constraint.explanation.size()>4096||!ValidScope(constraint.scope))return false;
 switch(constraint.type){
  case ConstraintType::RequiresFeature:case ConstraintType::PlatformEquals:case ConstraintType::ArchitectureEquals:case ConstraintType::BuildConfigurationEquals:case ConstraintType::ProjectEquals:case ConstraintType::RuntimeEnvironmentEquals:case ConstraintType::RequiresCapability:case ConstraintType::VersionAtLeast:case ConstraintType::VersionAtMost:return ValidId(constraint.expected);
  case ConstraintType::PropertyEquals:return ValidId(constraint.property_key);
  case ConstraintType::RequiresNode:case ConstraintType::ConflictsWithNode:return ValidId(constraint.target_node);
 }
 return false;
}
inline std::string NewStoreIdentity(){static std::atomic<std::uint64_t> sequence{0};std::random_device random;const auto entropy=(static_cast<std::uint64_t>(random())<<32)^random();const auto tick=static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());return std::to_string(entropy)+"-"+std::to_string(tick)+"-"+std::to_string(sequence.fetch_add(1,std::memory_order_relaxed));}
inline bool ValidId(const std::string& s){return !s.empty()&&s.size()<=256&&!std::isspace(static_cast<unsigned char>(s.front()))&&!std::isspace(static_cast<unsigned char>(s.back()))&&std::none_of(s.begin(),s.end(),[](unsigned char ch){return std::iscntrl(ch)!=0||std::isspace(ch);});}
inline bool ValidSource(const Source& s){return !s.Empty()&&s.Valid();}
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
 if(!ValidContext(c))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Context contains invalid identity or metadata fields","context"));
 for(const auto&[id,n]:nodes){
  if(!ValidId(id)||id!=n.id||!ValidId(n.kind))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node.id and Node.kind must be valid",id));
  if(!n.version.empty()&&!Version(n.version))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node.version must be a valid semantic version",id));
  if(!ValidMetadata(n.properties)||n.label.size()>2048||std::any_of(n.label.begin(),n.label.end(),[](unsigned char ch){return std::iscntrl(ch)!=0;}))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node.label or Node.properties contains invalid metadata",id));
  if(!ValidSource(n.source))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node provenance is incomplete, revoked, or invalidated",id));
  std::set<std::string> ids;
  for(const auto&x:n.constraints){
   if(!ValidId(x.id)||!ids.insert(x.id).second)return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node.constraints[].id must be unique and valid",id,{x.id}));
   if(!ValidConstraintShape(x))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Node.constraints[] has an invalid required field for its constraint type",id,{x.id}));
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
  if(static_cast<unsigned>(e.type)>static_cast<unsigned>(EdgeType::Replaces))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge.type is outside the declared relationship schema",id));
  if(!ValidMetadata(e.properties)||e.reason.size()>4096||std::any_of(e.reason.begin(),e.reason.end(),[](unsigned char ch){return std::iscntrl(ch)!=0;}))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge.reason or Edge.properties contains invalid metadata",id));
  if(!ValidSource(e.source))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge provenance is incomplete, revoked, or invalidated",id));
  if(!nodes.contains(e.from)||!nodes.contains(e.to))return Result<void>::Failure(MakeError(ErrorCode::DanglingReference,"Edge endpoint is missing",id));
  if(e.from==e.to&&Orders(e.type))return Result<void>::Failure(MakeError(ErrorCode::CycleDetected,"Ordering self-cycle at node: "+e.from,e.from,{id}));
  if(Orders(e.type)){adj[e.from].push_back(e.to);++degree[e.to];}
  // ConflictsWith is declarative graph data. Co-selection is rejected by DependencyResolver, not by graph ingestion.
 }
 for(const auto&[id,e]:edges){
  std::set<std::string> constraintIds;
  for(const auto& x:e.constraints){
   if(!ValidId(x.id)||!constraintIds.insert(x.id).second)return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge.constraints[].id must be unique and valid",id,{x.id}));
   if(!ValidConstraintShape(x))return Result<void>::Failure(MakeError(ErrorCode::InvalidArgument,"Edge.constraints[] has an invalid required field for its constraint type",id,{x.id}));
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
  struct CycleFrame{std::string node;std::size_t next{};};
  for(const auto&[root,_]:nodes){
   if(color[root]!=0||!cycleNodes.empty())continue;
   std::vector<CycleFrame> stack{{root,0}};color[root]=1;nodePath.push_back(root);
   while(!stack.empty()&&cycleNodes.empty()){
    auto& frame=stack.back();const auto& outgoing=cycleAdj[frame.node];
    if(frame.next>=outgoing.size()){
     color[frame.node]=2;stack.pop_back();nodePath.pop_back();if(!edgePath.empty())edgePath.pop_back();continue;
    }
    const auto&[next,edgeId]=outgoing[frame.next++];
    if(color[next]==0){edgePath.push_back(edgeId);color[next]=1;nodePath.push_back(next);stack.push_back({next,0});}
    else if(color[next]==1){
     const auto at=std::find(nodePath.begin(),nodePath.end(),next);const auto offset=static_cast<std::size_t>(at-nodePath.begin());
     cycleNodes.assign(at,nodePath.end());cycleNodes.push_back(next);
     cycleEdges.assign(edgePath.begin()+static_cast<std::ptrdiff_t>(offset),edgePath.end());cycleEdges.push_back(edgeId);
    }
   }
  }
  std::string description;for(std::size_t i=0;i<cycleNodes.size();++i){if(i)description+=" -> ";description+=cycleNodes[i];}
  return Result<void>::Failure(MakeError(ErrorCode::CycleDetected,"Execution-order cycle: "+description,cycleNodes.empty()?std::string{}:cycleNodes.front(),std::move(cycleEdges)));
 }
 return Result<void>::Success();
}
}
class Snapshot final {
 std::string id_;std::uint64_t revision_{};Context context_;std::map<std::string,Node> nodes_;std::map<std::string,Edge> edges_;GraphIndexes indexes_;
 Snapshot(std::string id,std::uint64_t rev,Context c,std::map<std::string,Node> n,std::map<std::string,Edge> e):id_(std::move(id)),revision_(rev),context_(std::move(c)),nodes_(std::move(n)),edges_(std::move(e)),indexes_(rev){
  const auto contextKey=GraphIndexes::ContextKey(context_.project,context_.platform,context_.architecture,context_.build_configuration,context_.runtime_environment);
  for(const auto&[edgeId,edge]:edges_){
   indexes_.AddAdjacency(edgeId,edge.from,edge.to);
   indexes_.AddType(edgeId,static_cast<unsigned>(edge.type));
   indexes_.AddSource(edgeId,edge.source.system);
   indexes_.AddContext(edgeId,contextKey);
   for(const auto& constraint:edge.constraints){const auto& scope=constraint.scope;indexes_.AddContext(edgeId,GraphIndexes::ContextKey(scope.project,scope.platform,scope.architecture,scope.build_configuration,scope.runtime_environment));}
  }
 }
 friend class SnapshotStore;
 friend class SnapshotRepository;
 friend class CycleAnalyzer;
public:
 const std::string& Id()const noexcept{return id_;}std::uint64_t Revision()const noexcept{return revision_;}
 const Context& GetContext()const noexcept{return context_;}const auto& Nodes()const noexcept{return nodes_;}const auto& Edges()const noexcept{return edges_;}
 const Node* FindNode(const std::string&id)const noexcept{auto i=nodes_.find(id);return i==nodes_.end()?nullptr:&i->second;}
 const Edge* FindEdge(const std::string&id)const noexcept{auto i=edges_.find(id);return i==edges_.end()?nullptr:&i->second;}
 std::vector<const Edge*> Outgoing(const std::string&id)const{return Resolve(indexes_.Outgoing(id));}
 std::vector<const Edge*> Incoming(const std::string&id)const{return Resolve(indexes_.Incoming(id));}
 const std::vector<std::string>& OutgoingIds(const std::string& id)const noexcept{return indexes_.Outgoing(id);}
 const std::vector<std::string>& IncomingIds(const std::string& id)const noexcept{return indexes_.Incoming(id);}
 const std::vector<std::string>& EdgeIdsByType(EdgeType type)const noexcept{return indexes_.ByType(static_cast<unsigned>(type));}
 const std::vector<std::string>& EdgeIdsBySource(const std::string& source)const noexcept{return indexes_.BySource(source);}
 const std::vector<std::string>& EdgeIdsByContext(const std::string& context)const noexcept{return indexes_.ByContext(context);}
 std::vector<const Edge*> OutgoingByType(EdgeType type)const{return Resolve(indexes_.ByType(static_cast<unsigned>(type)));}
 std::vector<const Edge*> EdgesBySource(const std::string& sourceSystem)const{return Resolve(indexes_.BySource(sourceSystem));}
 std::vector<const Edge*> EdgesByContext(const std::string& contextKey)const{return Resolve(indexes_.ByContext(contextKey));}
 const GraphIndexes& Indexes()const noexcept{return indexes_;}
 std::size_t ApproximateMemoryBytes()const noexcept{
  std::size_t total=sizeof(*this)+indexes_.ApproximateMemoryBytes();
  const auto sourceBytes=[](const SourceReference& source){return source.system.capacity()+source.record_id.capacity()+source.revision.capacity()+source.fingerprint.capacity()+source.captured_at_utc.capacity()+source.entity_uri.capacity();};
  const auto constraintBytes=[&](const Constraint& c){return sizeof(Constraint)+c.id.capacity()+c.expected.capacity()+c.target_node.capacity()+c.explanation.capacity()+c.property_key.capacity()+c.scope.project.capacity()+c.scope.platform.capacity()+c.scope.architecture.capacity()+c.scope.build_configuration.capacity()+c.scope.runtime_environment.capacity();};
  for(const auto&[id,node]:nodes_){total+=sizeof(Node)+id.capacity()+node.kind.capacity()+node.label.capacity()+node.version.capacity()+sourceBytes(node.source);for(const auto&[key,value]:node.properties)total+=key.capacity()+value.capacity();for(const auto& constraint:node.constraints)total+=constraintBytes(constraint);}
  for(const auto&[id,edge]:edges_){total+=sizeof(Edge)+id.capacity()+edge.from.capacity()+edge.to.capacity()+edge.reason.capacity()+sourceBytes(edge.source);for(const auto&[key,value]:edge.properties)total+=key.capacity()+value.capacity();for(const auto& constraint:edge.constraints)total+=constraintBytes(constraint);}
  total+=context_.project.capacity()+context_.platform.capacity()+context_.architecture.capacity()+context_.build_configuration.capacity()+context_.runtime_environment.capacity();
  for(const auto&[key,value]:context_.properties)total+=key.capacity()+value.capacity();for(const auto& value:context_.features)total+=value.capacity();for(const auto& value:context_.capabilities)total+=value.capacity();
  return total;
 }
 static std::string ContextIndexKey(const Context& c){return GraphIndexes::ContextKey(c.project,c.platform,c.architecture,c.build_configuration,c.runtime_environment);}
private:
 std::vector<const Edge*> Resolve(const std::vector<std::string>& ids)const{std::vector<const Edge*> result;result.reserve(ids.size());for(const auto& id:ids)if(const auto* edge=FindEdge(id))result.push_back(edge);return result;}
};
using SnapshotPtr=std::shared_ptr<const Snapshot>;
struct GraphEvent {
 std::string id,previous_snapshot_id,snapshot_id;
 std::uint64_t revision{},logical_time{};
 Context context;
 Source source;
 std::vector<Source> sources;
 std::vector<std::string> changed_node_ids,removed_node_ids,changed_edge_ids,removed_edge_ids;
 bool context_changed{false};
};
class GraphAuditTrail;
std::shared_ptr<GraphAuditTrail> CreateGraphAuditTrail();
void RecordGraphAudit(const std::shared_ptr<GraphAuditTrail>&,const GraphEvent&,const std::string&,bool);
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
  ~Subscription();
  void Reset()noexcept;
  explicit operator bool()const noexcept{return id_!=0&&!state_.expired();}
 };
 Subscription Subscribe(std::function<void(const GraphEvent&)> callback);
 void Publish(GraphEvent event);
 std::size_t DispatchPending(std::size_t maximum_events=64);
 std::size_t PendingCount()const;
 std::vector<GraphEvent> History()const;
};
class Transaction;
class SnapshotStore final {
 mutable std::mutex mutex_;std::string store_id_;SnapshotPtr current_;GraphEventBus events_;std::shared_ptr<GraphAuditTrail> audit_;
 Result<SnapshotPtr> Publish(const SnapshotPtr&,Context,std::map<std::string,Node>,std::map<std::string,Edge>,std::string,bool);
 friend class Transaction;
public:
 SnapshotStore():store_id_(detail::NewStoreIdentity()),current_(std::shared_ptr<const Snapshot>(new Snapshot("graph-"+store_id_+"-0",0,{}, {}, {}))),audit_(CreateGraphAuditTrail()){}
 SnapshotStore(const SnapshotStore&)=delete;SnapshotStore&operator=(const SnapshotStore&)=delete;
 // Trusted in-process access. User-facing consumers should use Read or Export with an authenticated principal.
 SnapshotPtr Current()const{std::lock_guard l(mutex_);return current_;}
 Result<SnapshotPtr> Read(const GraphPrincipal& principal,const SourceTrustPolicy& policy)const{
  if(!detail::ValidId(principal.id)||!principal.Has(GraphPermission::Read))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Principal lacks graph read permission",principal.id));
  SnapshotPtr snapshot;{std::lock_guard lock(mutex_);snapshot=current_;}
  for(const auto&[id,node]:snapshot->Nodes())if(!policy.CanRead(node.source,principal))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Source trust policy denies reading a graph node",id));
  for(const auto&[id,edge]:snapshot->Edges())if(!policy.CanRead(edge.source,principal))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Source trust policy denies reading a graph relationship",id));
  return Result<SnapshotPtr>::Success(std::move(snapshot));
 }
 Result<SnapshotPtr> Export(const GraphPrincipal& principal,const SourceTrustPolicy& policy)const{
  if(!detail::ValidId(principal.id)||!principal.Has(GraphPermission::Read)||!principal.Has(GraphPermission::Export))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Principal lacks graph export permission",principal.id));
  SnapshotPtr snapshot;{std::lock_guard lock(mutex_);snapshot=current_;}
  for(const auto&[id,node]:snapshot->Nodes())if(!policy.CanExport(node.source,principal))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Source trust policy denies exporting a graph node",id));
  for(const auto&[id,edge]:snapshot->Edges())if(!policy.CanExport(edge.source,principal))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Source trust policy denies exporting a graph relationship",id));
  return Result<SnapshotPtr>::Success(std::move(snapshot));
 }
 const std::string& StoreId()const noexcept{return store_id_;}
 GraphEventBus& Events()noexcept{return events_;}const GraphEventBus& Events()const noexcept{return events_;}
 Result<std::shared_ptr<const GraphAuditTrail>> ReadAuditTrail(const GraphPrincipal& principal)const{
  if(!detail::ValidId(principal.id)||!principal.Has(GraphPermission::Read))return Result<std::shared_ptr<const GraphAuditTrail>>::Failure(detail::MakeError(ErrorCode::PermissionDenied,"Principal lacks graph audit read permission",principal.id));
  std::lock_guard lock(mutex_);return Result<std::shared_ptr<const GraphAuditTrail>>::Success(audit_);
 }
 // Trusted in-process access. User-facing consumers should use ReadAuditTrail.
 std::shared_ptr<const GraphAuditTrail> AuditTrail()const noexcept{return audit_;}
 Transaction BeginTransaction();
};
class Transaction final {
 SnapshotStore* store_{};SnapshotPtr base_;Context context_;std::map<std::string,Node> nodes_;std::map<std::string,Edge> edges_;GraphPrincipal principal_{GraphPrincipal::LocalSystem()};SourceTrustPolicy trust_policy_{};bool approval_requested_{},finished_{};
 Transaction(SnapshotStore&s,SnapshotPtr b):store_(&s),base_(std::move(b)),context_(base_->GetContext()),nodes_(base_->Nodes()),edges_(base_->Edges()){}
 friend class SnapshotStore;
public:
 Transaction(const Transaction&)=delete;Transaction&operator=(const Transaction&)=delete;
 Transaction(Transaction&&o)noexcept:store_(std::exchange(o.store_,nullptr)),base_(std::move(o.base_)),context_(std::move(o.context_)),nodes_(std::move(o.nodes_)),edges_(std::move(o.edges_)),principal_(std::move(o.principal_)),trust_policy_(std::move(o.trust_policy_)),approval_requested_(o.approval_requested_),finished_(std::exchange(o.finished_,true)){}
 Transaction&operator=(Transaction&&o)noexcept{if(this!=&o){Rollback();store_=std::exchange(o.store_,nullptr);base_=std::move(o.base_);context_=std::move(o.context_);nodes_=std::move(o.nodes_);edges_=std::move(o.edges_);principal_=std::move(o.principal_);trust_policy_=std::move(o.trust_policy_);approval_requested_=o.approval_requested_;finished_=std::exchange(o.finished_,true);}return *this;}
 bool IsOpen()const noexcept{return store_&&!finished_;}std::uint64_t BaseRevision()const noexcept{return base_?base_->Revision():0;}
 const Context& DraftContext()const noexcept{return context_;}const std::map<std::string,Node>& DraftNodes()const noexcept{return nodes_;}const std::map<std::string,Edge>& DraftEdges()const noexcept{return edges_;}
 Result<void> SetPrincipal(GraphPrincipal principal,SourceTrustPolicy policy={}){
  if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));
  if(!detail::ValidId(principal.id)||!principal.Has(GraphPermission::Read)||!principal.Has(GraphPermission::Modify))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Principal must have a valid identity and graph modify permission",principal.id));
  principal_=std::move(principal);trust_policy_=std::move(policy);return Result<void>::Success();
 }
 Result<void> RequestApproval(const GraphPrincipal& principal,const SourceTrustPolicy& policy){
  if(!IsOpen())return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));
  if(!detail::ValidId(principal.id)||!principal.Has(GraphPermission::Read)||!principal.Has(GraphPermission::Modify)||!principal.Has(GraphPermission::Approve))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Principal lacks graph modify or approval permission",principal.id));
  for(const auto&[id,node]:nodes_)if(!policy.CanApprove(node.source,principal))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Node source is not trusted enough for approval",id));
  for(const auto&[id,edge]:edges_)if(!policy.CanApprove(edge.source,principal))return Result<void>::Failure(detail::MakeError(ErrorCode::InvalidState,"Edge source is not trusted enough for approval",id));
  principal_=principal;trust_policy_=policy;approval_requested_=true;return Result<void>::Success();
 }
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
 Result<SnapshotPtr> Commit(){
  if(!IsOpen())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidState,"Transaction is closed"));
  if(!principal_.Has(GraphPermission::Modify))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidState,"Graph modify permission is required",principal_.id));
  for(const auto&[id,node]:nodes_)if(!trust_policy_.CanModify(node.source,principal_))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidState,"Node source is not authorized for modification",id));
  for(const auto&[id,edge]:edges_)if(!trust_policy_.CanModify(edge.source,principal_))return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidState,"Edge source is not authorized for modification",id));
  auto r=store_->Publish(base_,context_,nodes_,edges_,principal_.id,approval_requested_);if(r||r.Failure().code==ErrorCode::RevisionConflict){finished_=true;store_=nullptr;}return r;}
 void Rollback()noexcept{if(finished_)return;nodes_.clear();edges_.clear();finished_=true;store_=nullptr;}
};
inline Result<SnapshotPtr> SnapshotStore::Publish(const SnapshotPtr&base,Context c,std::map<std::string,Node>n,std::map<std::string,Edge>e,std::string actor,bool approved){
 auto valid=detail::Validate(c,n,e);if(!valid)return Result<SnapshotPtr>::Failure(valid.Failure());SnapshotPtr previous,next;
 {std::lock_guard l(mutex_);if(!base||current_.get()!=base.get()||current_->Revision()!=base->Revision())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::RevisionConflict,"Graph changed since transaction began"));previous=current_;auto rev=current_->Revision()+1;next=std::shared_ptr<const Snapshot>(new Snapshot("graph-"+store_id_+"-"+std::to_string(rev),rev,std::move(c),std::move(n),std::move(e)));current_=next;}
 GraphEvent event;event.id=next->Id()+":committed";event.previous_snapshot_id=previous->Id();event.snapshot_id=next->Id();event.revision=next->Revision();event.logical_time=next->Revision();event.context=next->GetContext();
 const auto sameSource=[](const Source&a,const Source&b){return a.system==b.system&&a.record_id==b.record_id&&a.revision==b.revision&&a.fingerprint==b.fingerprint&&a.captured_at_utc==b.captured_at_utc&&a.entity_uri==b.entity_uri&&a.trust==b.trust&&a.status==b.status;};
 const auto sameScope=[](const ConstraintScope&a,const ConstraintScope&b){return a.project==b.project&&a.platform==b.platform&&a.architecture==b.architecture&&a.build_configuration==b.build_configuration&&a.runtime_environment==b.runtime_environment&&a.features==b.features;};
 const auto sameConstraints=[&](const std::vector<Constraint>&a,const std::vector<Constraint>&b){
  if(a.size()!=b.size())return false;auto left=a,right=b;
  const auto byId=[](const Constraint&x,const Constraint&y){return x.id<y.id;};std::sort(left.begin(),left.end(),byId);std::sort(right.begin(),right.end(),byId);
  for(std::size_t i=0;i<left.size();++i){const auto&x=left[i];const auto&y=right[i];if(x.id!=y.id||x.type!=y.type||x.expected!=y.expected||x.target_node!=y.target_node||x.explanation!=y.explanation||x.property_key!=y.property_key||!sameScope(x.scope,y.scope))return false;}return true;
 };
 const auto addSource=[&](const Source& source){if(source.Empty())return;for(const auto& existing:event.sources)if(sameSource(existing,source))return;event.sources.push_back(source);};
 event.context_changed=previous->GetContext().project!=next->GetContext().project||previous->GetContext().platform!=next->GetContext().platform||previous->GetContext().architecture!=next->GetContext().architecture||previous->GetContext().build_configuration!=next->GetContext().build_configuration||previous->GetContext().runtime_environment!=next->GetContext().runtime_environment||previous->GetContext().features!=next->GetContext().features||previous->GetContext().properties!=next->GetContext().properties||previous->GetContext().capabilities!=next->GetContext().capabilities;
 for(const auto&[id,node]:next->Nodes()){
  const auto* before=previous->FindNode(id);
  const bool changed=!before||before->kind!=node.kind||before->label!=node.label||before->version!=node.version||!sameSource(before->source,node.source)||before->properties!=node.properties||!sameConstraints(before->constraints,node.constraints);
  if(changed){event.changed_node_ids.push_back(id);addSource(node.source);if(before)addSource(before->source);}
 }
 for(const auto&[id,node]:previous->Nodes())if(!next->FindNode(id)){event.removed_node_ids.push_back(id);addSource(node.source);}
 for(const auto&[id,edge]:next->Edges()){
  const auto* before=previous->FindEdge(id);
  const bool changed=!before||before->from!=edge.from||before->to!=edge.to||before->type!=edge.type||!sameSource(before->source,edge.source)||before->reason!=edge.reason||before->properties!=edge.properties||!sameConstraints(before->constraints,edge.constraints);
  if(changed){event.changed_edge_ids.push_back(id);addSource(edge.source);if(before)addSource(before->source);}
 }
 for(const auto&[id,edge]:previous->Edges())if(!next->FindEdge(id)){event.removed_edge_ids.push_back(id);addSource(edge.source);}
 if(!event.sources.empty())event.source=event.sources.front();
 RecordGraphAudit(audit_,event,actor,approved);
 current_=next;
 try{events_.Publish(std::move(event));}catch(...){/* Event delivery must never turn an already-published snapshot into a reported commit failure. */}return Result<SnapshotPtr>::Success(std::move(next));
}
inline Transaction SnapshotStore::BeginTransaction(){return Transaction(*this,Current());}
}
