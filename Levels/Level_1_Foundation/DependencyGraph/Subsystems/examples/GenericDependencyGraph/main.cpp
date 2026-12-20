#include "GPlatform/DependencyGraph/DependencyGraph.hpp"
#include <iostream>
using namespace GPlatform::DependencyGraph;
static Node N(const std::string&id,const std::string&kind){Node n;n.id=id;n.kind=kind;n.label=id;n.version="1.0.0";n.source={"generic-graph-example",id,"1"};if(kind=="module")n.properties["module.api"]="1";return n;}
static Edge E(const std::string&id,const std::string&from,const std::string&to,EdgeType type=EdgeType::Requires){Edge e;e.id=id;e.from=from;e.to=to;e.type=type;e.reason="The application requires this module or capability.";e.source={"generic-graph-example",id,"1"};return e;}
int main(){
 SnapshotStore graph;auto transaction=graph.BeginTransaction();Context context;context.project="sample-project";context.platform="windows";context.architecture="x64";context.build_configuration="release";context.runtime_environment="editor";context.features.insert("shader-model-6");if(!transaction.SetContext(context))return 1;
 auto application=N("application","application"),renderer=N("renderer","module"),shader=N("shader-library","module"),capability=N("capability/shader-model-6","capability");
 if(!transaction.AddNode(application)||!transaction.AddNode(renderer)||!transaction.AddNode(shader)||!transaction.AddNode(capability))return 2;
 if(!transaction.AddEdge(E("application-renderer","application","renderer"))||!transaction.AddEdge(E("renderer-shader-model","renderer","capability/shader-model-6"))||!transaction.AddEdge(E("shader-library-provides-sm6","shader-library","capability/shader-model-6",EdgeType::Provides)))return 3;
 Constraint feature;feature.id="renderer-requires-sm6";feature.type=ConstraintType::RequiresFeature;feature.expected="shader-model-6";feature.explanation="The renderer requires the selected graphics feature.";if(!transaction.AddConstraint("renderer",feature))return 4;
 auto committed=transaction.Commit();if(!committed){std::cerr<<committed.Failure().message<<"\n";for(const auto& diagnostic:committed.Failure().diagnostics)std::cerr<<diagnostic.code<<": "<<diagnostic.message<<"\n";return 5;}
 auto dependencies=GraphAnalyzer::Descendants(*committed.Value(),"application");if(!dependencies)return 6;
 std::cout<<"revision="<<committed.Value()->Revision()<<" reachable-dependencies="<<dependencies.Value().size()<<"\n";
 ResolutionRequest request;request.roots={"application"};request.policy.maximum_search_states=1000;auto resolution=DependencyResolver::Resolve(*committed.Value(),request);if(!resolution){std::cerr<<resolution.Failure().message<<"\n";return 7;}
 std::cout<<"resolved-nodes="<<resolution.Value().selected_nodes.size()<<"\n";for(const auto& decision:resolution.Value().decisions)std::cout<<"provider "<<decision.capability<<" -> "<<decision.provider<<": "<<decision.explanation<<"\n";
 GraphSchemaRegistry schemas;EntitySchema moduleSchema;moduleSchema.kind="module";moduleSchema.version=2;moduleSchema.required_properties={"module.api","module.abi"};if(!schemas.Register(moduleSchema))return 8;
 const auto diagnostics=schemas.Validate(*committed.Value());std::cout<<"schema-diagnostics="<<diagnostics.size()<<"\n";for(const auto& diagnostic:diagnostics)std::cout<<diagnostic.code<<" ["<<static_cast<unsigned>(diagnostic.severity)<<"] "<<diagnostic.subject_id<<": "<<diagnostic.message<<" | action: "<<diagnostic.recommended_action<<"\n";
 auto winner=graph.BeginTransaction();auto stale=graph.BeginTransaction();if(!winner.AddNode(N("audio","module"))||!stale.AddNode(N("physics","module")))return 9;
 if(!winner.Commit())return 10;auto conflict=stale.Commit();if(conflict||conflict.Failure().code!=ErrorCode::RevisionConflict)return 11;
 const auto explanation=GraphExplorerQuery::Explain(conflict.Failure());std::cout<<"stale transaction rejected: "<<explanation.decision<<"\n";
 return 0;
}
