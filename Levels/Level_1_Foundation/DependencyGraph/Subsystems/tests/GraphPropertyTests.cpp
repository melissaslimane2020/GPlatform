#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
#include <random>
#include <map>
using namespace GPlatform::DependencyGraph;
int main(){
 for(std::uint32_t seed=1;seed<=12;++seed){
  SnapshotStore store;auto tx=store.BeginTransaction();std::mt19937 random(seed);constexpr int count=32;
  for(int i=0;i<count;++i){Node node;node.id="node-"+std::to_string(i);node.kind="generated";node.source={"graph-property-tests",node.id,"seed-"+std::to_string(seed)};assert(tx.AddNode(node));}
  for(int dependent=1;dependent<count;++dependent)for(int dependency=0;dependency<dependent;++dependency)if((random()%7)==0){Edge edge;edge.id="edge-"+std::to_string(dependent)+"-"+std::to_string(dependency);edge.from="node-"+std::to_string(dependent);edge.to="node-"+std::to_string(dependency);edge.type=EdgeType::Requires;edge.source={"graph-property-tests",edge.id,"seed-"+std::to_string(seed)};assert(tx.AddEdge(edge));}
  auto snapshot=tx.Commit();assert(snapshot);auto order=GraphAnalyzer::TopologicalOrder(*snapshot.Value());assert(order&&order.Value().size()==count);std::map<std::string,std::size_t> position;for(std::size_t i=0;i<order.Value().size();++i)position[order.Value()[i]]=i;
  for(const auto&[id,edge]:snapshot.Value()->Edges())assert(position.at(edge.to)<position.at(edge.from));
  for(int node=0;node<count;++node){auto ancestors=GraphAnalyzer::Ancestors(*snapshot.Value(),"node-"+std::to_string(node));assert(ancestors);for(const auto& ancestor:ancestors.Value())assert(position.at(ancestor)<position.at("node-"+std::to_string(node)));}
 }
 return 0;
}
