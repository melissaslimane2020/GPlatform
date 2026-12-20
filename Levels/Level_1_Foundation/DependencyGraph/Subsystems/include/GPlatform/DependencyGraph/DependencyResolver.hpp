#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
enum class ProviderPreference { HighestVersion, LowestVersion, LexicographicId };
struct CapabilityRequirement {
 std::string capability, minimum_version, maximum_version, requester;
 bool optional{false};
};
struct ResolutionPolicy {
 ProviderPreference preference{ProviderPreference::HighestVersion};
 bool include_optional{true};
 std::size_t maximum_backtracks{10000};
};
struct ResolutionRequest {
 std::vector<std::string> roots;
 std::vector<CapabilityRequirement> capabilities;
 ResolutionPolicy policy;
};
struct ProviderDecision { std::string capability, provider, version, requester, explanation; };
struct ResolutionResult {
 std::vector<std::string> selected_nodes, omitted_optional;
 std::vector<ProviderDecision> decisions;
 std::vector<std::string> diagnostics;
 std::size_t explored_states{};
};
class DependencyResolver final {
 struct Pending { CapabilityRequirement requirement; };
 static bool VersionAllowed(const Node& n,const CapabilityRequirement& r) {
  if(!r.minimum_version.empty()){int c=detail::CompareVersion(n.version,r.minimum_version);if(c==2||c<0)return false;}
  if(!r.maximum_version.empty()){int c=detail::CompareVersion(n.version,r.maximum_version);if(c==2||c>0)return false;}
  return true;
 }
 static bool Conflicts(const Snapshot& s,const std::set<std::string>& selected,const std::string& candidate) {
  if(selected.contains(candidate))return false;
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::ConflictsWith){
   if((e.from==candidate&&selected.contains(e.to))||(e.to==candidate&&selected.contains(e.from)))return true;
  }return false;
 }
 static std::vector<const Node*> Providers(const Snapshot& s,const std::string& capability,const CapabilityRequirement& req,const ResolutionPolicy& policy) {
  std::vector<const Node*> out;
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::Provides&&e.to==capability){
   auto n=s.FindNode(e.from);if(n&&VersionAllowed(*n,req))out.push_back(n);
  }
  std::sort(out.begin(),out.end(),[&](const Node*a,const Node*b){
   if(policy.preference==ProviderPreference::LexicographicId)return a->id<b->id;
   int c=detail::CompareVersion(a->version,b->version);
   if(c!=0&&c!=2)return policy.preference==ProviderPreference::HighestVersion?c>0:c<0;
   return a->id<b->id;
  });return out;
 }
public:
 static Result<ResolutionResult> Resolve(const Snapshot& s,const ResolutionRequest& request) {
  if(request.roots.empty()&&request.capabilities.empty())
   return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Resolution requires at least one root or capability"));
  if(request.policy.maximum_backtracks==0)
   return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"maximum_backtracks must be positive"));
  ResolutionResult result;std::set<std::string> selected;std::vector<Pending> pending;
  for(const auto& root:request.roots){if(!s.FindNode(root))return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::NotFound,"Requested root does not exist",root));selected.insert(root);}
  for(const auto& r:request.capabilities){if(r.capability.empty())return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Capability name is empty",r.requester));if(!r.optional||request.policy.include_optional)pending.push_back({r});}
  std::set<std::string> expanded;
  auto add_dependencies=[&](const std::string& id){
   std::vector<std::string> work{id};
   while(!work.empty()){
    auto current=work.back();work.pop_back();if(!expanded.insert(current).second)continue;
    for(auto e:s.Outgoing(current)){
     if(e->type==EdgeType::Requires){if(selected.insert(e->to).second)work.push_back(e->to);}
     else if(e->type==EdgeType::OptionalRequires){CapabilityRequirement r;r.capability=e->to;r.requester=current;r.optional=true;if(request.policy.include_optional)pending.push_back({r});}
    }
   }
  };
  for(const auto& id:selected)add_dependencies(id);
  std::size_t backtracks=0;
  auto solve=[&](auto&& self,std::size_t index)->bool{
   if(index>=pending.size())return true;
   if(++result.explored_states>request.policy.maximum_backtracks)return false;
   const auto req=pending[index].requirement;
   auto providers=Providers(s,req.capability,req,request.policy);
   if(providers.empty()){
    if(req.optional){result.omitted_optional.push_back(req.capability);result.diagnostics.push_back("Optional capability '"+req.capability+"' has no compatible provider.");return self(self,index+1);}
    result.diagnostics.push_back("No provider satisfies capability '"+req.capability+"' requested by '"+req.requester+"'.");return false;
   }
   for(const Node* provider:providers){
    if(Conflicts(s,selected,provider->id))continue;
    auto savedSelected=selected;auto savedExpanded=expanded;auto savedPending=pending;
    auto oldDecisionCount=result.decisions.size(),oldOmitted=result.omitted_optional.size(),oldDiag=result.diagnostics.size();
    selected.insert(provider->id);
    result.decisions.push_back({req.capability,provider->id,provider->version,req.requester,"Selected compatible provider using deterministic policy."});
    add_dependencies(provider->id);
    if(self(self,index+1))return true;
    selected=std::move(savedSelected);expanded=std::move(savedExpanded);pending=std::move(savedPending);
    result.decisions.resize(oldDecisionCount);result.omitted_optional.resize(oldOmitted);result.diagnostics.resize(oldDiag);++backtracks;
    if(result.explored_states>request.policy.maximum_backtracks)break;
   }
   if(req.optional){result.omitted_optional.push_back(req.capability);result.diagnostics.push_back("Optional capability '"+req.capability+"' was omitted because every provider conflicts.");return self(self,index+1);}
   result.diagnostics.push_back("All providers for capability '"+req.capability+"' conflict with the current selection.");return false;
  };
  if(!solve(solve,0)){
   const auto reason=result.explored_states>request.policy.maximum_backtracks?"Resolution search limit exceeded.":"No compatible dependency solution exists.";
   return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::ConstraintViolation,reason,result.diagnostics.empty()?std::string{}:result.diagnostics.back()));
  }
  // Expand mandatory node-to-node requirements to a fixed point and validate conflicts.
  std::vector<std::string> work(selected.begin(),selected.end());
  for(std::size_t i=0;i<work.size();++i){auto id=work[i];for(auto e:s.Outgoing(id)){
   if(e->type==EdgeType::Requires){if(!s.FindNode(e->to))return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::DanglingReference,"Required dependency is missing",e->id));if(selected.insert(e->to).second)work.push_back(e->to);}
  }}
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::ConflictsWith&&selected.contains(e.from)&&selected.contains(e.to))
   return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::ConstraintViolation,"Selected set contains conflicting nodes",e.id));
  result.selected_nodes.assign(selected.begin(),selected.end());return Result<ResolutionResult>::Success(std::move(result));
 }
};
}
