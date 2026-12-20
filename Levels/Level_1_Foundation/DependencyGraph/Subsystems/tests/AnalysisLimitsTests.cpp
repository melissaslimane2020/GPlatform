#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <cassert>
using namespace GPlatform::DependencyGraph;
static Node N(const std::string&id){Node n;n.id=id;n.kind="test";n.source={"analysis-limits",id,"1"};return n;}
static Edge E(const std::string&id,const std::string&from,const std::string&to){Edge e;e.id=id;e.from=from;e.to=to;e.type=EdgeType::Requires;e.source={"analysis-limits",id,"1"};return e;}
int main(){
 SnapshotStore store;auto tx=store.BeginTransaction();for(int i=0;i<4;++i)assert(tx.AddNode(N("n"+std::to_string(i))));for(int i=1;i<4;++i)assert(tx.AddEdge(E("e"+std::to_string(i),"n"+std::to_string(i-1),"n"+std::to_string(i))));auto snapshot=tx.Commit();assert(snapshot);
 AnalysisOptions options;auto ancestors=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(ancestors&&ancestors.Value().size()==3);
 auto descendants=BoundedGraphAnalyzer::Descendants(*snapshot.Value(),"n0",{},options);assert(descendants&&descendants.Value().size()==3);
 options.max_depth=1;auto depthLimited=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(!depthLimited&&depthLimited.Failure().code==ErrorCode::ResourceLimitExceeded);
 options=AnalysisOptions{};options.max_results=1;auto resultLimited=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(!resultLimited&&resultLimited.Failure().code==ErrorCode::ResourceLimitExceeded);
 options=AnalysisOptions{};options.max_visited_nodes=1;auto visitLimited=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(!visitLimited&&visitLimited.Failure().code==ErrorCode::ResourceLimitExceeded);
 options=AnalysisOptions{};options.cancellation.Cancel();auto cancelled=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(!cancelled&&cancelled.Failure().code==ErrorCode::Cancelled);
 options=AnalysisOptions{};options.max_depth=2;auto boundedPath=BoundedGraphAnalyzer::Paths(*snapshot.Value(),"n3","n0",{},64,options);assert(!boundedPath&&boundedPath.Failure().code==ErrorCode::ResourceLimitExceeded);
 options=AnalysisOptions{};auto completePath=BoundedGraphAnalyzer::Paths(*snapshot.Value(),"n3","n0",{},64,options);assert(completePath&&completePath.Value().size()==1&&completePath.Value()[0].edges.size()==3);
 options=AnalysisOptions{};options.cancellation.Cancel();auto cancelledPath=BoundedGraphAnalyzer::Paths(*snapshot.Value(),"n3","n0",{},64,options);assert(!cancelledPath&&cancelledPath.Failure().code==ErrorCode::Cancelled);
 options=AnalysisOptions{};options.timeout=std::chrono::milliseconds(0);auto invalid=BoundedGraphAnalyzer::Ancestors(*snapshot.Value(),"n3",{},options);assert(!invalid&&invalid.Failure().code==ErrorCode::InvalidArgument);
 return 0;
}