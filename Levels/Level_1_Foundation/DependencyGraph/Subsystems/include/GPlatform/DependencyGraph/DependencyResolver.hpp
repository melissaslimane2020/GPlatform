#pragma once
#include "Graph.hpp"
#include "VersionRange.hpp"
#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
enum class ProviderPreference { HighestVersion, LowestVersion, LexicographicId };
struct CapabilityRequirement {
 std::string capability, minimum_version, maximum_version, requester, version_range;
 bool optional{false};
};
struct ResolutionPolicy {
 ProviderPreference preference{ProviderPreference::HighestVersion};
 bool include_optional{true};
 std::size_t maximum_search_states{10000};
 std::vector<std::string> preferred_sources;
 std::string priority_property{"dependency.priority"};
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
  if(!r.version_range.empty()){auto range=VersionRange::Parse(r.version_range);if(!range||!range->Contains(n.version))return false;}
  if(!r.minimum_version.empty()){int c=detail::CompareVersion(n.version,r.minimum_version);if(c==2||c<0)return false;}
  if(!r.maximum_version.empty()){int c=detail::CompareVersion(n.version,r.maximum_version);if(c==2||c>0)return false;}
  return true;
 }
 static bool Applies(const Edge& edge,const Context& context) {
  return std::all_of(edge.constraints.begin(),edge.constraints.end(),[&](const Constraint& constraint){return detail::Active(constraint.scope,context);});
 }
 static bool Conflicts(const Snapshot& s,const std::set<std::string>& selected,const std::string& candidate) {
  if(selected.contains(candidate))return false;
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::ConflictsWith&&Applies(e,s.GetContext())){
   if((e.from==candidate&&selected.contains(e.to))||(e.to==candidate&&selected.contains(e.from)))return true;
  }return false;
 }
 static bool HasConflict(const Snapshot& s,const std::set<std::string>& selected) {
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::ConflictsWith&&Applies(e,s.GetContext())&&selected.contains(e.from)&&selected.contains(e.to))return true;
  return false;
 }
 static std::vector<const Node*> Providers(const Snapshot& s,const std::string& capability,const CapabilityRequirement& req,const ResolutionPolicy& policy) {
  std::vector<const Node*> out;
  for(const auto&[_,e]:s.Edges())if(e.type==EdgeType::Provides&&e.to==capability&&Applies(e,s.GetContext())){
   auto n=s.FindNode(e.from);if(n&&VersionAllowed(*n,req))out.push_back(n);
  }
  auto sourceRank=[&](const Node* n){auto i=std::find(policy.preferred_sources.begin(),policy.preferred_sources.end(),n->source.system);return i==policy.preferred_sources.end()?policy.preferred_sources.size():static_cast<std::size_t>(i-policy.preferred_sources.begin());};
  auto priority=[&](const Node* n){auto i=n->properties.find(policy.priority_property);if(i==n->properties.end())return 0;int value=0;auto r=std::from_chars(i->second.data(),i->second.data()+i->second.size(),value);return r.ec==std::errc{}&&r.ptr==i->second.data()+i->second.size()?value:0;};
  std::sort(out.begin(),out.end(),[&](const Node*a,const Node*b){
   const auto ar=sourceRank(a),br=sourceRank(b);if(ar!=br)return ar<br;
   const auto ap=priority(a),bp=priority(b);if(ap!=bp)return ap>bp;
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
  if(request.policy.maximum_search_states==0)
   return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"maximum_search_states must be positive"));
  ResolutionResult result;std::set<std::string> selected;std::vector<Pending> pending;
  for(const auto& root:request.roots){if(!s.FindNode(root))return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::NotFound,"Requested root does not exist",root));selected.insert(root);}
  for(const auto& r:request.capabilities){if(r.capability.empty())return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Capability name is empty",r.requester));if(!s.FindNode(r.capability))return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::NotFound,"Capability node does not exist",r.capability));if(!r.optional||request.policy.include_optional)pending.push_back({r});else result.omitted_optional.push_back(r.capability);}
  std::set<std::string> expanded;
  auto add_dependencies=[&](const std::string& id){
   std::vector<std::string> work{id};
   while(!work.empty()){
    auto current=work.back();work.pop_back();if(!expanded.insert(current).second)continue;
    for(auto e:s.Outgoing(current)){
     if(!Applies(*e,s.GetContext()))continue;
     if(e->type==EdgeType::Requires||e->type==EdgeType::OptionalRequires){
      const auto* target=s.FindNode(e->to);
      if(target&&target->kind=="capability"){CapabilityRequirement r;r.capability=e->to;r.requester=current;r.optional=e->type==EdgeType::OptionalRequires;if(!r.optional||request.policy.include_optional)pending.push_back({r});else result.omitted_optional.push_back(e->to);}
      else if(e->type==EdgeType::Requires||(e->type==EdgeType::OptionalRequires&&request.policy.include_optional)){if(selected.insert(e->to).second)work.push_back(e->to);}
      else if(e->type==EdgeType::OptionalRequires)result.omitted_optional.push_back(e->to);
     }
    }
   }
  };
  for(const auto& id:selected)add_dependencies(id);
  std::string lastFailure;std::map<std::string,std::string> assignments;
  auto solve=[&](auto&& self,std::size_t index)->bool{
   if(index>=pending.size())return true;
   if(++result.explored_states>request.policy.maximum_search_states)return false;
   const auto req=pending[index].requirement;
   auto providers=Providers(s,req.capability,req,request.policy);
   if(providers.empty()){
    if(req.optional){result.omitted_optional.push_back(req.capability);result.diagnostics.push_back("Optional capability '"+req.capability+"' has no compatible provider.");return self(self,index+1);}
    lastFailure="No provider satisfies capability '"+req.capability+"' requested by '"+req.requester+"'.";result.diagnostics.push_back(lastFailure);return false;
   }
   for(const Node* provider:providers){
     const auto assigned=assignments.find(req.capability);
     const bool alreadyAssigned=assigned!=assignments.end();
     if((alreadyAssigned&&assigned->second!=provider->id)||(!alreadyAssigned&&Conflicts(s,selected,provider->id)))continue;
     auto savedSelected=selected;auto savedExpanded=expanded;auto savedPending=pending;auto savedAssignments=assignments;
     auto oldDecisionCount=result.decisions.size(),oldOmitted=result.omitted_optional.size(),oldDiag=result.diagnostics.size();
     if(!alreadyAssigned){
      selected.insert(provider->id);assignments[req.capability]=provider->id;
      result.decisions.push_back({req.capability,provider->id,provider->version,req.requester,"Selected compatible provider using deterministic policy."});
      add_dependencies(provider->id);
     }
     if(!HasConflict(s,selected)&&self(self,index+1))return true;
    selected=std::move(savedSelected);expanded=std::move(savedExpanded);pending=std::move(savedPending);assignments=std::move(savedAssignments);
    result.decisions.resize(oldDecisionCount);result.omitted_optional.resize(oldOmitted);result.diagnostics.resize(oldDiag);
    if(result.explored_states>request.policy.maximum_search_states)break;
   }
   if(req.optional){result.omitted_optional.push_back(req.capability);result.diagnostics.push_back("Optional capability '"+req.capability+"' was omitted because every provider conflicts.");return self(self,index+1);}
   lastFailure="All providers for capability '"+req.capability+"' conflict with the current selection.";result.diagnostics.push_back(lastFailure);return false;
  };
  if(!solve(solve,0)){
   const auto reason=result.explored_states>request.policy.maximum_search_states?"Resolution search limit exceeded.":"No compatible dependency solution exists.";
   return Result<ResolutionResult>::Failure(detail::MakeError(result.explored_states>request.policy.maximum_search_states?ErrorCode::ResourceLimitExceeded:ErrorCode::ConstraintViolation,reason,lastFailure));
  }
  if(HasConflict(s,selected))return Result<ResolutionResult>::Failure(detail::MakeError(ErrorCode::ConstraintViolation,"Selected set contains conflicting nodes"));
  result.selected_nodes.assign(selected.begin(),selected.end());return Result<ResolutionResult>::Success(std::move(result));
 }
};
}
