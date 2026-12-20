#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node NodeOf(const char* id){Node n;n.id=id;n.kind="test";n.source.system="graph-analysis-tests";n.source.record_id=id;n.source.revision="1";return n;}
static Edge EdgeOf(const char* id,const char* from,const char* to,EdgeType type){Edge e;e.id=id;e.from=from;e.to=to;e.type=type;e.reason=id;e.source.system="graph-analysis-tests";e.source.record_id=id;e.source.revision="1";return e;}
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();assert(tx.AddNode(NodeOf("app")));assert(tx.AddNode(NodeOf("renderer")));assert(tx.AddNode(NodeOf("mesh")));
 assert(tx.AddEdge(EdgeOf("app-renderer","app","renderer",EdgeType::Requires)));assert(tx.AddEdge(EdgeOf("renderer-mesh","renderer","mesh",EdgeType::Requires)));assert(tx.AddEdge(EdgeOf("mesh-app-ref","mesh","app",EdgeType::References)));
 auto snapshot=tx.Commit();assert(snapshot);auto descendants=GraphAnalyzer::Descendants(*snapshot.Value(),"app");assert(descendants&&descendants.Value().size()==2);auto paths=GraphAnalyzer::Paths(*snapshot.Value(),"app","mesh");assert(paths&&paths.Value().size()==1&&paths.Value()[0].nodes.size()==3&&paths.Value()[0].edges.size()==2&&paths.Value()[0].reasons.size()==2);auto components=GraphAnalyzer::WeakComponents(*snapshot.Value());assert(components&&components.Value().size()==1&&components.Value()[0].size()==3);auto impact=GraphAnalyzer::AnalyzeImpact(*snapshot.Value(),"mesh");assert(impact&&impact.Value().directly_related.size()==1&&impact.Value().directly_related[0]=="renderer"&&!impact.Value().evidence_paths.empty());
 auto order=GraphAnalyzer::TopologicalOrder(*snapshot.Value());assert(order&&order.Value().size()==3&&order.Value()[0]=="mesh"&&order.Value()[2]=="app");
 auto cycles=CycleAnalyzer::Analyze(*snapshot.Value(),{EdgeType::Requires,EdgeType::References});assert(cycles&&cycles.Value().size()==1);
 assert(cycles.Value()[0].cycle_edges.size()==3&&!cycles.Value()[0].blocks_execution_order);
 assert(cycles.Value()[0].component_nodes.size()==3&&cycles.Value()[0].affected_nodes.empty());
 return 0;
}
