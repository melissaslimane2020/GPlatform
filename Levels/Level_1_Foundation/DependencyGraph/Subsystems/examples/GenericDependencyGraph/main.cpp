#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <iostream>
using namespace GPlatform::DependencyGraph;
static Node N(const std::string&id,const std::string&kind){Node n;n.id=id;n.kind=kind;n.label=id;n.source={"generic-graph-example",id,"1"};return n;}
static Edge E(const std::string&id,const std::string&from,const std::string&to){Edge e;e.id=id;e.from=from;e.to=to;e.type=EdgeType::Requires;e.reason="The application requires this module.";e.source={"generic-graph-example",id,"1"};return e;}
int main(){
 SnapshotStore graph;auto transaction=graph.BeginTransaction();Context context;context.project="sample-project";context.platform="windows";context.architecture="x64";context.build_configuration="release";context.runtime_environment="editor";if(!transaction.SetContext(context))return 1;
 if(!transaction.AddNode(N("application","application"))||!transaction.AddNode(N("renderer","module"))||!transaction.AddNode(N("shader-library","module")))return 2;
 if(!transaction.AddEdge(E("application-renderer","application","renderer"))||!transaction.AddEdge(E("renderer-shaders","renderer","shader-library")))return 3;
 auto committed=transaction.Commit();if(!committed){std::cerr<<committed.Failure().message<<"\n";return 4;}
 auto dependencies=GraphAnalyzer::Descendants(*committed.Value(),"application");if(!dependencies)return 5;
 std::cout<<"revision="<<committed.Value()->Revision()<<" dependencies="<<dependencies.Value().size()<<"\n";
 auto winner=graph.BeginTransaction();auto stale=graph.BeginTransaction();if(!winner.AddNode(N("audio","module"))||!stale.AddNode(N("physics","module")))return 6;
 if(!winner.Commit())return 7;auto conflict=stale.Commit();if(conflict||conflict.Failure().code!=ErrorCode::RevisionConflict)return 8;
 std::cout<<"stale transaction rejected with RevisionConflict\n";
 return 0;
}