#pragma once
#include "Graph.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace GPlatform::DependencyGraph {
struct CycleDiagnostic {
 std::vector<std::string> component_nodes;
 std::vector<std::string> cycle_nodes;
 std::vector<std::string> cycle_edges;
 std::vector<EdgeType> cycle_edge_types;
 std::vector<std::string> affected_nodes;
 Context context;
 std::string classification;
 bool blocks_execution_order{false};
};
class CycleAnalyzer final {
public:
 static Result<std::vector<CycleDiagnostic>> Analyze(const Transaction& transaction,
  const std::set<EdgeType>& types={EdgeType::Requires,EdgeType::OptionalRequires,EdgeType::BuildsOn,EdgeType::LoadsAfter,EdgeType::InitializesAfter}) {
  if(!transaction.IsOpen())return Result<std::vector<CycleDiagnostic>>::Failure(detail::MakeError(ErrorCode::InvalidState,"Cannot analyze a closed graph transaction"));
  Snapshot draft("draft-"+std::to_string(transaction.BaseRevision()),transaction.BaseRevision()+1,transaction.DraftContext(),transaction.DraftNodes(),transaction.DraftEdges());
  return Analyze(draft,types);
 }
 static Result<std::vector<CycleDiagnostic>> Analyze(const Snapshot& snapshot,
  const std::set<EdgeType>& types={EdgeType::Requires,EdgeType::OptionalRequires,EdgeType::BuildsOn,EdgeType::LoadsAfter,EdgeType::InitializesAfter}) {
  std::map<std::string,std::vector<const Edge*>> adjacency;
  for(const auto&[id,_]:snapshot.Nodes())adjacency[id];
  for(const auto&[id,e]:snapshot.Edges())if(types.empty()||types.contains(e.type))adjacency[e.from].push_back(&e);
  for(auto&[_,edges]:adjacency)std::sort(edges.begin(),edges.end(),[](auto a,auto b){return a->id<b->id;});
  std::map<std::string,int> index,low;std::set<std::string> onStack;std::vector<std::string> stack;int next=0;
  std::vector<std::vector<std::string>> components;
  auto visit=[&](auto&& self,const std::string& v)->void{
   index[v]=low[v]=next++;stack.push_back(v);onStack.insert(v);
   for(const auto* edge:adjacency[v]){const auto& w=edge->to;if(!index.contains(w)){self(self,w);low[v]=(std::min)(low[v],low[w]);}else if(onStack.contains(w))low[v]=(std::min)(low[v],index[w]);}
   if(low[v]==index[v]){std::vector<std::string> c;for(;;){auto w=stack.back();stack.pop_back();onStack.erase(w);c.push_back(w);if(w==v)break;}std::sort(c.begin(),c.end());components.push_back(std::move(c));}
  };
  for(const auto&[id,_]:adjacency)if(!index.contains(id))visit(visit,id);
  std::vector<CycleDiagnostic> result;
  for(const auto& component:components){
   std::set<std::string> members(component.begin(),component.end());
   bool cyclic=component.size()>1;
   if(!cyclic&&!component.empty())for(const auto* e:adjacency[component.front()])if(e->to==component.front())cyclic=true;
   if(!cyclic)continue;
   CycleDiagnostic d;d.component_nodes=component;d.context=snapshot.GetContext();
   std::map<std::string,int> color;std::vector<std::string> nodes,edges;
   auto find=[&](auto&& self,const std::string& v)->bool{
    color[v]=1;nodes.push_back(v);
    for(const auto* e:adjacency[v])if(members.contains(e->to)){
     if(color[e->to]==0){edges.push_back(e->id);if(self(self,e->to))return true;edges.pop_back();}
     else if(color[e->to]==1){auto it=std::find(nodes.begin(),nodes.end(),e->to);auto offset=static_cast<std::size_t>(it-nodes.begin());d.cycle_nodes.assign(it,nodes.end());d.cycle_nodes.push_back(e->to);d.cycle_edges.assign(edges.begin()+static_cast<std::ptrdiff_t>(offset),edges.end());d.cycle_edges.push_back(e->id);return true;}
    }
    nodes.pop_back();color[v]=2;return false;
   };
   for(const auto& id:component)if(color[id]==0&&find(find,id))break;
   for(const auto& edgeId:d.cycle_edges)if(const auto* edge=snapshot.FindEdge(edgeId))d.cycle_edge_types.push_back(edge->type);
   d.blocks_execution_order=!d.cycle_edge_types.empty()&&std::all_of(d.cycle_edge_types.begin(),d.cycle_edge_types.end(),detail::Orders);d.classification=d.blocks_execution_order?"execution-order-blocking":"non-ordering-or-mixed";
   std::set<std::string> affected;std::vector<std::string> work(component.begin(),component.end());
   while(!work.empty()){auto current=work.back();work.pop_back();for(const auto* e:snapshot.Incoming(current))if((types.empty()||types.contains(e->type))&&!members.contains(e->from)&&affected.insert(e->from).second)work.push_back(e->from);}
   d.affected_nodes.assign(affected.begin(),affected.end());result.push_back(std::move(d));
  }
  return Result<std::vector<CycleDiagnostic>>::Success(std::move(result));
 }
};
}