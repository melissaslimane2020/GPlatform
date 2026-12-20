#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const std::string&id,const std::string&kind){Node n;n.id=id;n.kind=kind;n.label=id;n.source={"explorer-source",id,"1"};return n;}
static Edge E(const std::string&id,const std::string&from,const std::string&to){Edge e;e.id=id;e.from=from;e.to=to;e.type=EdgeType::Requires;e.source={"explorer-source",id,"1"};e.reason="dependency";return e;}
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();Context context;context.project="explorer-project";context.platform="linux";context.architecture="x64";assert(tx.SetContext(context));assert(tx.AddNode(N("application","application")));assert(tx.AddNode(N("mesh","asset")));assert(tx.AddNode(N("texture","asset")));assert(tx.AddEdge(E("application-mesh","application","mesh")));assert(tx.AddEdge(E("mesh-texture","mesh","texture")));auto snapshot=tx.Commit();assert(snapshot);
 GraphExplorerFilter filter;filter.kind="asset";filter.page_size=1;auto first=GraphExplorerQuery::Search(*snapshot.Value(),filter);assert(first&&first.Value().total_nodes==2&&first.Value().node_ids.size()==1&&first.Value().next_offset);
 filter.offset=*first.Value().next_offset;auto second=GraphExplorerQuery::Search(*snapshot.Value(),filter);assert(second&&second.Value().node_ids.size()==1&&!second.Value().next_offset);
 filter={};filter.source_system="explorer-source";auto sourcePage=GraphExplorerQuery::Search(*snapshot.Value(),filter);assert(sourcePage&&sourcePage.Value().total_edges==2);
 filter={};filter.edge_type=EdgeType::Requires;auto typePage=GraphExplorerQuery::Search(*snapshot.Value(),filter);assert(typePage&&typePage.Value().edge_ids.size()==2);
 filter={};filter.context_key=Snapshot::ContextIndexKey(snapshot.Value()->GetContext());auto contextPage=GraphExplorerQuery::Search(*snapshot.Value(),filter);assert(contextPage&&contextPage.Value().edge_ids.size()==2);
 auto details=GraphExplorerQuery::Details(*snapshot.Value(),"mesh");assert(details&&details.Value().incoming_edge_ids.size()==1&&details.Value().outgoing_edge_ids.size()==1);
 auto impact=GraphExplorerQuery::Impact(*snapshot.Value(),"texture");assert(impact&&impact.Value().transitively_affected.size()==2);
 GraphExplorerFilter cancelledFilter;cancelledFilter.options.cancellation.Cancel();auto cancelledSearch=GraphExplorerQuery::Search(*snapshot.Value(),cancelledFilter);assert(!cancelledSearch&&cancelledSearch.Failure().code==ErrorCode::Cancelled);
 GraphExplorerFilter limitedFilter;limitedFilter.options.max_visited_nodes=1;auto limitedSearch=GraphExplorerQuery::Search(*snapshot.Value(),limitedFilter);assert(!limitedSearch&&limitedSearch.Failure().code==ErrorCode::ResourceLimitExceeded);
 auto conflictTx=store.BeginTransaction();Edge conflict;conflict.id="mesh-conflicts-texture";conflict.from="mesh";conflict.to="texture";conflict.type=EdgeType::ConflictsWith;conflict.source={"explorer-source","conflict","1"};assert(conflictTx.AddEdge(conflict));auto conflictSnapshot=conflictTx.Commit();assert(conflictSnapshot);auto conflicts=GraphExplorerQuery::Conflicts(*conflictSnapshot.Value());assert(conflicts&&conflicts.Value().size()==1);
 AnalysisOptions pathOptions;auto paths=GraphExplorerQuery::Paths(*snapshot.Value(),"application","texture",pathOptions);assert(paths&&paths.Value().size()==1&&paths.Value()[0].edges.size()==2);
 auto diagnostics=GraphExplorerQuery::Diagnostics(*snapshot.Value());assert(diagnostics&&!diagnostics.Value().empty());
 AnalysisOptions detailLimits;detailLimits.max_visited_nodes=0;auto detailLimited=GraphExplorerQuery::Details(*snapshot.Value(),"mesh",detailLimits);assert(!detailLimited&&detailLimited.Failure().code==ErrorCode::InvalidArgument);
 AnalysisOptions compareLimits;compareLimits.max_visited_nodes=1;auto compareLimited=GraphExplorerQuery::Compare(*snapshot.Value(),*snapshot.Value(),compareLimits);assert(!compareLimited&&compareLimited.Failure().code==ErrorCode::ResourceLimitExceeded);
 auto missing=GraphExplorerQuery::Details(*snapshot.Value(),"missing");assert(!missing&&missing.Failure().code==ErrorCode::NotFound);
 return 0;
}