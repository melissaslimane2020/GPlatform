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
 SnapshotStore pathStore;auto pathTx=pathStore.BeginTransaction();assert(pathTx.AddNode(NodeOf("path-root")));assert(pathTx.AddNode(NodeOf("path-left")));assert(pathTx.AddNode(NodeOf("path-right")));assert(pathTx.AddNode(NodeOf("path-target")));
 assert(pathTx.AddEdge(EdgeOf("path-a-left","path-root","path-left",EdgeType::Requires)));assert(pathTx.AddEdge(EdgeOf("path-b-right","path-root","path-right",EdgeType::Requires)));assert(pathTx.AddEdge(EdgeOf("path-c-left-target","path-left","path-target",EdgeType::Requires)));assert(pathTx.AddEdge(EdgeOf("path-d-right-target","path-right","path-target",EdgeType::Requires)));auto pathSnapshot=pathTx.Commit();assert(pathSnapshot);
 auto truncated=GraphAnalyzer::Paths(*pathSnapshot.Value(),"path-root","path-target",{},1);assert(!truncated&&truncated.Failure().code==ErrorCode::ResourceLimitExceeded);
 auto allPaths=GraphAnalyzer::Paths(*pathSnapshot.Value(),"path-root","path-target",{},2);assert(allPaths&&allPaths.Value().size()==2);auto impactPaths=GraphAnalyzer::AnalyzeImpact(*pathSnapshot.Value(),"path-target");assert(impactPaths&&impactPaths.Value().evidence_paths.size()==3);auto shortest=GraphAnalyzer::FindPath(*pathSnapshot.Value(),"path-root","path-target");assert(shortest&&shortest.Value().edges.size()==2&&shortest.Value().reasons.size()==2);
 AnalysisOptions pathBudget;pathBudget.max_visited_nodes=1;auto edgeLimited=GraphAnalyzer::Paths(*pathSnapshot.Value(),"path-root","path-target",{},8,pathBudget);assert(!edgeLimited&&edgeLimited.Failure().code==ErrorCode::ResourceLimitExceeded);
 AnalysisOptions pathCancelled;pathCancelled.cancellation.Cancel();auto cancelledPaths=GraphAnalyzer::Paths(*pathSnapshot.Value(),"path-root","path-target",{},8,pathCancelled);assert(!cancelledPaths&&cancelledPaths.Failure().code==ErrorCode::Cancelled);
 return 0;
}
