#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const char* id){Node n;n.id=id;n.kind="test";n.source.system="cycle-analyzer-tests";n.source.record_id=id;n.source.revision="1";return n;}
static Edge E(const char* id,const char* from,const char* to,EdgeType type){Edge e;e.id=id;e.from=from;e.to=to;e.type=type;e.source.system="cycle-analyzer-tests";e.source.record_id=id;e.source.revision="1";return e;}
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Context context;context.project="cycle-test";context.platform="linux";assert(tx.SetContext(context));for(const char* id:{"consumer","a","b","c"})assert(tx.AddNode(N(id)));
 assert(tx.AddEdge(E("consumer-a","consumer","a",EdgeType::Requires)));assert(tx.AddEdge(E("a-b","a","b",EdgeType::Requires)));assert(tx.AddEdge(E("b-c","b","c",EdgeType::Requires)));assert(tx.AddEdge(E("c-a","c","a",EdgeType::References)));
 auto snapshot=tx.Commit();assert(snapshot);auto cycles=CycleAnalyzer::Analyze(*snapshot.Value(),{EdgeType::Requires,EdgeType::References});assert(cycles&&cycles.Value().size()==1);
 const auto& cycle=cycles.Value().front();assert(cycle.component_nodes.size()==3&&cycle.cycle_edges.size()==3&&!cycle.blocks_execution_order);
 assert(cycle.affected_nodes.size()==1&&cycle.affected_nodes.front()=="consumer");assert(cycle.context.project=="cycle-test"&&cycle.context.platform=="linux"&&cycle.classification=="non-ordering-or-mixed");
 auto executionOnly=CycleAnalyzer::Analyze(*snapshot.Value());assert(executionOnly&&executionOnly.Value().empty());
 return 0;
}
