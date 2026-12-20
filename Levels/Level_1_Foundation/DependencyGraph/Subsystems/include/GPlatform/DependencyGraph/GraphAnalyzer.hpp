#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <queue>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct DependencyPath { std::vector<std::string> nodes; std::vector<std::string> edges; std::vector<std::string> reasons; };
struct GraphDifference {
 std::vector<std::string> added_nodes, removed_nodes, changed_nodes;
 std::vector<std::string> added_edges, removed_edges, changed_edges;
 bool context_changed{false};
 bool Empty() const noexcept { return !context_changed&&added_nodes.empty()&&removed_nodes.empty()&&changed_nodes.empty()&&added_edges.empty()&&removed_edges.empty()&&changed_edges.empty(); }
};
struct ImpactReport {
 std::string subject;
 std::vector<std::string> directly_related, transitively_affected;
 std::vector<DependencyPath> evidence_paths;
};
class GraphAnalyzer final {
 static bool Includes(const std::set<EdgeType>& types, EdgeType t) { return types.empty() || types.contains(t); }
 static std::vector<const Edge*> OrderedEdges(const Snapshot& s,const std::string& id,bool outgoing,const std::set<EdgeType>& types) {
  auto all=outgoing?s.Outgoing(id):s.Incoming(id);
  std::erase_if(all,[&](const Edge* e){return !Includes(types,e->type);});
  std::sort(all.begin(),all.end(),[](auto a,auto b){return a->id<b->id;}); return all;
 }
public:
 static Result<std::vector<std::string>> Ancestors(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  if(!s.FindNode(id)) return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  std::set<std::string> seen; std::queue<std::string> q;
  for(auto e:OrderedEdges(s,id,false,types)) if(seen.insert(e->from).second) q.push(e->from);
  while(!q.empty()){auto n=q.front();q.pop();for(auto e:OrderedEdges(s,n,false,types))if(seen.insert(e->from).second)q.push(e->from);}
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<std::string>> Descendants(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  if(!s.FindNode(id)) return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::NotFound,"Node not found",id));
  std::set<std::string> seen; std::queue<std::string> q;
  for(auto e:OrderedEdges(s,id,true,types)) if(seen.insert(e->to).second) q.push(e->to);
  while(!q.empty()){auto n=q.front();q.pop();for(auto e:OrderedEdges(s,n,true,types))if(seen.insert(e->to).second)q.push(e->to);}
  return Result<std::vector<std::string>>::Success(std::vector<std::string>(seen.begin(),seen.end()));
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& s,const std::string& from,const std::string& to,const std::set<EdgeType>& types={},std::size_t limit=64) {
  if(!s.FindNode(from)||!s.FindNode(to))return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::NotFound,"Path endpoint not found",!s.FindNode(from)?from:to));
  if(limit==0)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Path limit must be positive"));
  std::vector<DependencyPath> out; DependencyPath path; path.nodes.push_back(from); std::set<std::string> active{from};
  auto visit=[&](auto&& self,const std::string& n)->void{
   if(out.size()>=limit)return;
   if(n==to){out.push_back(path);return;}
   for(auto e:OrderedEdges(s,n,true,types)){if(active.contains(e->to))continue;active.insert(e->to);path.nodes.push_back(e->to);path.edges.push_back(e->id);path.reasons.push_back(e->reason);self(self,e->to);path.reasons.pop_back();path.edges.pop_back();path.nodes.pop_back();active.erase(e->to);if(out.size()>=limit)break;}
  }; visit(visit,from);
  return Result<std::vector<DependencyPath>>::Success(std::move(out));
 }
 static Result<std::vector<std::vector<std::string>>> WeakComponents(const Snapshot& s,const std::set<EdgeType>& types={}) {
  std::set<std::string> unseen;for(const auto&[id,_]:s.Nodes())unseen.insert(id);
  std::vector<std::vector<std::string>> groups;
  while(!unseen.empty()){auto seed=*unseen.begin();unseen.erase(seed);std::queue<std::string>q;q.push(seed);std::vector<std::string>g;
   while(!q.empty()){auto n=q.front();q.pop();g.push_back(n);
    for(auto e:s.Outgoing(n))if(Includes(types,e->type)&&unseen.erase(e->to))q.push(e->to);
    for(auto e:s.Incoming(n))if(Includes(types,e->type)&&unseen.erase(e->from))q.push(e->from);
   }std::sort(g.begin(),g.end());groups.push_back(std::move(g));
  }return Result<std::vector<std::vector<std::string>>>::Success(std::move(groups));
 }
 static Result<ImpactReport> AnalyzeImpact(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {
  auto direct=OrderedEdges(s,id,false,types);auto ancestors=Ancestors(s,id,types);
  if(!ancestors)return Result<ImpactReport>::Failure(ancestors.Failure());
  ImpactReport r;r.subject=id;for(auto e:direct)r.directly_related.push_back(e->from);r.transitively_affected=ancestors.Value();
  for(const auto& consumer:r.transitively_affected){auto p=Paths(s,consumer,id,types,1);if(p&& !p.Value().empty())r.evidence_paths.push_back(p.Value().front());}
  return Result<ImpactReport>::Success(std::move(r));
 }
 static GraphDifference Compare(const Snapshot& a,const Snapshot& b) {
  GraphDifference d;
  const auto& ac=a.GetContext();const auto& bc=b.GetContext();d.context_changed=ac.project!=bc.project||ac.platform!=bc.platform||ac.architecture!=bc.architecture||ac.build_configuration!=bc.build_configuration||ac.runtime_environment!=bc.runtime_environment||ac.features!=bc.features||ac.properties!=bc.properties||ac.capabilities!=bc.capabilities;
  for(const auto&[id,n]:a.Nodes()){auto p=b.FindNode(id);if(!p)d.removed_nodes.push_back(id);else if(n.kind!=p->kind||n.label!=p->label||n.version!=p->version||n.source.system!=p->source.system||n.source.record_id!=p->source.record_id||n.source.revision!=p->source.revision||n.source.fingerprint!=p->source.fingerprint||n.source.captured_at_utc!=p->source.captured_at_utc||n.source.entity_uri!=p->source.entity_uri||n.source.trust!=p->source.trust||n.source.status!=p->source.status||n.properties!=p->properties||n.constraints.size()!=p->constraints.size()||!std::equal(n.constraints.begin(),n.constraints.end(),p->constraints.begin(),p->constraints.end(),[](const Constraint&x,const Constraint&y){return x.id==y.id&&x.type==y.type&&x.expected==y.expected&&x.target_node==y.target_node&&x.explanation==y.explanation&&x.scope.project==y.scope.project&&x.scope.platform==y.scope.platform&&x.scope.architecture==y.scope.architecture&&x.scope.build_configuration==y.scope.build_configuration&&x.scope.runtime_environment==y.scope.runtime_environment&&x.scope.features==y.scope.features&&x.property_key==y.property_key;}))d.changed_nodes.push_back(id);}
  for(const auto&[id,n]:b.Nodes())if(!a.FindNode(id))d.added_nodes.push_back(id);
  for(const auto&[id,e]:a.Edges()){auto p=b.FindEdge(id);if(!p)d.removed_edges.push_back(id);else if(e.from!=p->from||e.to!=p->to||e.type!=p->type||e.reason!=p->reason||e.source.system!=p->source.system||e.source.record_id!=p->source.record_id||e.source.revision!=p->source.revision||e.source.fingerprint!=p->source.fingerprint||e.source.captured_at_utc!=p->source.captured_at_utc||e.source.entity_uri!=p->source.entity_uri||e.source.trust!=p->source.trust||e.source.status!=p->source.status||e.properties!=p->properties||e.constraints.size()!=p->constraints.size()||!std::equal(e.constraints.begin(),e.constraints.end(),p->constraints.begin(),p->constraints.end(),[](const Constraint&x,const Constraint&y){return x.id==y.id&&x.type==y.type&&x.expected==y.expected&&x.target_node==y.target_node&&x.explanation==y.explanation&&x.scope.project==y.scope.project&&x.scope.platform==y.scope.platform&&x.scope.architecture==y.scope.architecture&&x.scope.build_configuration==y.scope.build_configuration&&x.scope.runtime_environment==y.scope.runtime_environment&&x.scope.features==y.scope.features&&x.property_key==y.property_key;}))d.changed_edges.push_back(id);}
  for(const auto&[id,e]:b.Edges())if(!a.FindEdge(id))d.added_edges.push_back(id);
  return d;
 }
 static Result<std::vector<std::vector<std::string>>> StronglyConnectedComponents(const Snapshot& s,const std::set<EdgeType>& types={}) {
  std::map<std::string,std::vector<std::string>> adj;
  for(const auto&[id,_]:s.Nodes())adj[id];
  for(const auto&[_,e]:s.Edges())if(Includes(types,e.type))adj[e.from].push_back(e.to);
  for(auto&[_,v]:adj)std::sort(v.begin(),v.end());
  std::map<std::string,std::size_t> index,low;std::set<std::string> onStack;std::vector<std::string> stack;std::vector<std::vector<std::string>> groups;std::size_t next=0;
  auto visit=[&](auto&& self,const std::string& v)->void{
   index[v]=low[v]=next++;stack.push_back(v);onStack.insert(v);
   for(const auto& w:adj[v]){
    if(!index.contains(w)){self(self,w);low[v]=(std::min)(low[v],low[w]);}
    else if(onStack.contains(w))low[v]=(std::min)(low[v],index[w]);
   }
   if(low[v]==index[v]){std::vector<std::string> group;for(;;){auto w=stack.back();stack.pop_back();onStack.erase(w);group.push_back(w);if(w==v)break;}std::sort(group.begin(),group.end());groups.push_back(std::move(group));}
  };
  for(const auto&[id,_]:adj)if(!index.contains(id))visit(visit,id);
  std::sort(groups.begin(),groups.end(),[](const auto&a,const auto&b){return a.front()<b.front();});
  return Result<std::vector<std::vector<std::string>>>::Success(std::move(groups));
 }
 static Result<std::vector<std::string>> TopologicalOrder(const Snapshot& s,const std::set<EdgeType>& types={EdgeType::Requires,EdgeType::OptionalRequires,EdgeType::BuildsOn,EdgeType::LoadsAfter,EdgeType::InitializesAfter}) {
  std::map<std::string,std::size_t> degree;std::map<std::string,std::vector<std::string>> users;
  for(const auto&[id,_]:s.Nodes())degree[id]=0;
  for(const auto&[_,e]:s.Edges())if(Includes(types,e.type)){++degree[e.from];users[e.to].push_back(e.from);}
  for(auto&[_,v]:users)std::sort(v.begin(),v.end());
  std::set<std::string> ready;for(const auto&[id,d]:degree)if(d==0)ready.insert(id);
  std::vector<std::string> order;while(!ready.empty()){auto id=*ready.begin();ready.erase(ready.begin());order.push_back(id);for(const auto& next:users[id])if(--degree[next]==0)ready.insert(next);}
  if(order.size()!=degree.size())return Result<std::vector<std::string>>::Failure(detail::MakeError(ErrorCode::CycleDetected,"Selected edge types contain a directed cycle"));
  return Result<std::vector<std::string>>::Success(std::move(order));
 }
 static std::size_t InDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Incoming(id))if(Includes(types,e->type))++n;return n;}
 static std::size_t OutDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Outgoing(id))if(Includes(types,e->type))++n;return n;}
};
}
