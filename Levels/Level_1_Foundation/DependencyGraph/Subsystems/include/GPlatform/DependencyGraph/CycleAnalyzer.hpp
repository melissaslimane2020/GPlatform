#pragma once
#include "Graph.hpp"
#include "GraphAnalyzer.hpp"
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
  auto components=GraphAnalyzer::StronglyConnectedComponents(snapshot,types);
  if(!components)return Result<std::vector<CycleDiagnostic>>::Failure(components.Failure());
  std::vector<CycleDiagnostic> result;
  for(const auto& component:components.Value()){
   std::set<std::string> members(component.begin(),component.end());
   bool cyclic=component.size()>1;
   if(!cyclic&&!component.empty())for(const auto* edge:adjacency.at(component.front()))if(edge->to==component.front())cyclic=true;
   if(!cyclic)continue;
   CycleDiagnostic diagnostic;diagnostic.component_nodes=component;diagnostic.context=snapshot.GetContext();
   struct Frame{std::string node;std::size_t next{};};
   std::map<std::string,int> color;std::vector<std::string> nodePath,edgePath;std::vector<Frame> search;bool foundCycle=false;
   for(const auto& root:component){
    if(foundCycle)break;if(color[root]!=0)continue;
    color[root]=1;nodePath.push_back(root);search.push_back({root,0});
    while(!search.empty()&&!foundCycle){
     auto& frame=search.back();const auto& outgoing=adjacency.at(frame.node);
     if(frame.next>=outgoing.size()){
      color[frame.node]=2;search.pop_back();nodePath.pop_back();if(!edgePath.empty())edgePath.pop_back();continue;
     }
     const auto* edge=outgoing[frame.next++];if(!members.contains(edge->to))continue;
     if(color[edge->to]==0){
      edgePath.push_back(edge->id);color[edge->to]=1;nodePath.push_back(edge->to);search.push_back({edge->to,0});
     }else if(color[edge->to]==1){
      const auto position=std::find(nodePath.begin(),nodePath.end(),edge->to);
      const auto offset=static_cast<std::size_t>(position-nodePath.begin());
      diagnostic.cycle_nodes.assign(position,nodePath.end());diagnostic.cycle_nodes.push_back(edge->to);
      diagnostic.cycle_edges.assign(edgePath.begin()+static_cast<std::ptrdiff_t>(offset),edgePath.end());diagnostic.cycle_edges.push_back(edge->id);
      foundCycle=true;
     }
    }
   }
   if(!foundCycle)return Result<std::vector<CycleDiagnostic>>::Failure(detail::MakeError(ErrorCode::InvalidState,"Strongly connected component did not yield a cycle witness",component.front()));
   for(const auto& edgeId:diagnostic.cycle_edges)if(const auto* edge=snapshot.FindEdge(edgeId))diagnostic.cycle_edge_types.push_back(edge->type);
   diagnostic.blocks_execution_order=!diagnostic.cycle_edge_types.empty()&&std::all_of(diagnostic.cycle_edge_types.begin(),diagnostic.cycle_edge_types.end(),detail::Orders);
   diagnostic.classification=diagnostic.blocks_execution_order?"execution-order-blocking":"non-ordering-or-mixed";
   std::set<std::string> affected;std::vector<std::string> work(component.begin(),component.end());
   while(!work.empty()){auto current=work.back();work.pop_back();for(const auto* edge:snapshot.Incoming(current))if((types.empty()||types.contains(edge->type))&&!members.contains(edge->from)&&affected.insert(edge->from).second)work.push_back(edge->from);}
   diagnostic.affected_nodes.assign(affected.begin(),affected.end());result.push_back(std::move(diagnostic));
  }
  return Result<std::vector<CycleDiagnostic>>::Success(std::move(result));
 }
};
}