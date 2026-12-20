#include "SceneSubsystemAdapter.hpp"
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
SceneSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Scene::SceneManager& manager) {
 using namespace GPlatform::DependencyGraph;
 const auto* scene=manager.GetCurrentScene();
 if(!scene||scene->id.empty())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::NotFound,"SceneManager has no active scene"));
 const auto& sourceGraph=manager.GetDependencyGraph();
 const auto dependencies=sourceGraph.DependenciesOf(scene->id);
 const auto dependents=sourceGraph.DependentsOf(scene->id);
 std::set<std::string> related(dependencies.begin(),dependencies.end());
 related.insert(dependents.begin(),dependents.end());
 std::vector<Node> nodes;std::vector<Edge> edges;
 Node current;current.id="scene/"+scene->id;current.kind="scene";current.label=scene->id;
 current.source={"SceneManager",scene->id,std::to_string(manager.GetGeneration())};
 current.properties["dirty"]=scene->dirty?"true":"false";
 current.properties["entity_count"]=std::to_string(scene->world.EntityCount());
 current.properties["unknown_component_records"]=std::to_string(scene->unknownComponentRecords.size());
 current.properties["lifecycle_state"]=std::to_string(static_cast<unsigned int>(manager.GetLifecycleState()));
 current.properties["generation"]=std::to_string(manager.GetGeneration());
 current.properties["current_path"]=manager.GetCurrentPath().generic_string();
 current.properties["last_error"]=manager.LastError();
 nodes.push_back(std::move(current));
 for(const auto& id:related){if(id.empty()||id==scene->id)continue;Node reference;reference.id="scene/"+id;reference.kind="scene-reference";reference.label=id;reference.source={"SceneDependencyGraph",id,std::to_string(manager.GetGeneration())};nodes.push_back(std::move(reference));}
 auto addEdge=[&](const std::string& from,const std::string& to,const std::string& kind){
  Edge edge;edge.id="scene-dependency/"+from+"->"+to;edge.from="scene/"+from;edge.to="scene/"+to;edge.type=EdgeType::Requires;edge.source={"SceneDependencyGraph",scene->id,std::to_string(manager.GetGeneration())};edge.reason=kind;edges.push_back(std::move(edge));
 };
 for(const auto& dependency:dependencies)addEdge(scene->id,dependency,"Active scene requires this scene.");
 for(const auto& dependent:dependents)addEdge(dependent,scene->id,"This scene is required by the dependent scene.");
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges));
}
}