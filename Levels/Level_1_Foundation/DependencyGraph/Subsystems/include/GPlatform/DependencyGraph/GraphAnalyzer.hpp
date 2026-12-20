#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <queue>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct DependencyPath { std::vector<std::string> nodes; std::vector<std::string> edges; };
struct GraphDifference {
 std::vector<std::string> added_nodes, removed_nodes, changed_nodes;
 std::vector<std::string> added_edges, removed_edges, changed_edges;
 bool context_changed{false};\n bool Empty() const noexcept { return !context_changed&&added_nodes.empty()&&removed_nodes.empty()&&changed_nodes.empty()&&added_edges.empty()&&removed_edges.empty()&&changed_edges.empty(); }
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
  return Result<std::vector<std::string>>::Success({seen.begin(),seen.end()});
 }
 static Result<std::vector<DependencyPath>> Paths(const Snapshot& s,const std::string& from,const std::string& to,const std::set<EdgeType>& types={},std::size_t limit=64) {
  if(!s.FindNode(from)||!s.FindNode(to))return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::NotFound,"Path endpoint not found",!s.FindNode(from)?from:to));
  if(limit==0)return Result<std::vector<DependencyPath>>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Path limit must be positive"));
  std::vector<DependencyPath> out; DependencyPath path; path.nodes.push_back(from); std::set<std::string> active{from};
  auto visit=[&](auto&& self,const std::string& n)->void{
   if(out.size()>=limit)return;
   if(n==to){out.push_back(path);return;}
   for(auto e:OrderedEdges(s,n,true,types)){if(active.contains(e->to))continue;active.insert(e->to);path.nodes.push_back(e->to);path.edges.push_back(e->id);self(self,e->to);path.edges.pop_back();path.nodes.pop_back();active.erase(e->to);if(out.size()>=limit)break;}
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
  auto direct=OrderedEdges(s,id,true,types);auto descendants=Descendants(s,id,types);
  if(!descendants)return Result<ImpactReport>::Failure(descendants.Failure());
  ImpactReport r;r.subject=id;for(auto e:direct)r.directly_related.push_back(e->to);r.transitively_affected=descendants.Value();
  for(const auto& target:r.transitively_affected){auto p=Paths(s,id,target,types,1);if(p&& !p.Value().empty())r.evidence_paths.push_back(p.Value().front());}
  return Result<ImpactReport>::Success(std::move(r));
 }
 static GraphDifference Compare(const Snapshot& a,const Snapshot& b) {
  GraphDifference d;\n  const auto& ac=a.GetContext();const auto& bc=b.GetContext();d.context_changed=ac.project!=bc.project||ac.platform!=bc.platform||ac.architecture!=bc.architecture||ac.build_configuration!=bc.build_configuration||ac.runtime_environment!=bc.runtime_environment||ac.features!=bc.features||ac.properties!=bc.properties;
  for(const auto&[id,n]:a.Nodes()){auto p=b.FindNode(id);if(!p)d.removed_nodes.push_back(id);else if(n.kind!=p->kind||n.label!=p->label||n.version!=p->version||n.source.system!=p->source.system||n.source.record_id!=p->source.record_id||n.source.revision!=p->source.revision||n.properties!=p->properties||n.constraints.size()!=p->constraints.size()||!std::equal(n.constraints.begin(),n.constraints.end(),p->constraints.begin(),p->constraints.end(),[](const Constraint&x,const Constraint&y){return x.id==y.id&&x.type==y.type&&x.expected==y.expected&&x.target_node==y.target_node&&x.explanation==y.explanation;}))d.changed_nodes.push_back(id);}
  for(const auto&[id,n]:b.Nodes())if(!a.FindNode(id))d.added_nodes.push_back(id);
  for(const auto&[id,e]:a.Edges()){auto p=b.FindEdge(id);if(!p)d.removed_edges.push_back(id);else if(e.from!=p->from||e.to!=p->to||e.type!=p->type||e.reason!=p->reason||e.properties!=p->properties||e.constraints.size()!=p->constraints.size()||!std::equal(e.constraints.begin(),e.constraints.end(),p->constraints.begin(),p->constraints.end(),[](const Constraint&x,const Constraint&y){return x.id==y.id&&x.type==y.type&&x.expected==y.expected&&x.target_node==y.target_node&&x.explanation==y.explanation;}))d.changed_edges.push_back(id);}
  for(const auto&[id,e]:b.Edges())if(!a.FindEdge(id))d.added_edges.push_back(id);
  return d;
 }
 static std::size_t InDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Incoming(id))if(Includes(types,e->type))++n;return n;}
 static std::size_t OutDegree(const Snapshot& s,const std::string& id,const std::set<EdgeType>& types={}) {std::size_t n=0;for(auto e:s.Outgoing(id))if(Includes(types,e->type))++n;return n;}
};
}
