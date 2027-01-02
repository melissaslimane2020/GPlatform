#include "SceneSubsystemAdapter.hpp"
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
SceneSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Scene::SceneManager& manager) {
 using namespace GPlatform::DependencyGraph;
 const auto* activeScene=manager.GetCurrentScene();
 const auto& sourceGraph=manager.GetDependencyGraph();
 const auto& sceneIds=sourceGraph.RegisteredSceneIds();
 // An empty owner inventory is a valid state: publishing it retires stale scene nodes and edges.
 std::vector<Node> nodes;std::vector<Edge> edges;nodes.reserve(sceneIds.size());
 const std::string activeId=activeScene?activeScene->id:std::string{};
 for(const auto& id:sceneIds){
  if(id.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Scene dependency graph contains an empty scene identity"));
  Node node;node.id="scene/"+id;node.kind="scene";node.label=id;node.source={"SceneManager",id,std::to_string(manager.GetGeneration())};
  node.properties["active"]=id==activeId?"true":"false";node.properties["generation"]=std::to_string(manager.GetGeneration());
  if(activeScene&&id==activeId){node.properties["dirty"]=activeScene->dirty?"true":"false";node.properties["entity_count"]=std::to_string(activeScene->world.EntityCount());node.properties["unknown_component_records"]=std::to_string(activeScene->unknownComponentRecords.size());node.properties["lifecycle_state"]=std::to_string(static_cast<unsigned int>(manager.GetLifecycleState()));node.properties["current_path"]=manager.GetCurrentPath().generic_string();node.properties["last_error"]=manager.LastError();}
  nodes.push_back(std::move(node));
 }
 for(const auto& from:sceneIds)for(const auto& dependency:sourceGraph.DependenciesOf(from)){
  if(dependency.empty()||!sourceGraph.Contains(dependency))return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::DanglingReference,"Scene dependency references an unregistered scene",from));
  Edge edge;edge.id="scene-dependency/"+from+"->"+dependency;edge.from="scene/"+from;edge.to="scene/"+dependency;edge.type=EdgeType::Requires;edge.source={"SceneDependencyGraph",from,std::to_string(manager.GetGeneration())};edge.reason="Scene dependency graph declares that the source scene requires the target scene.";edges.push_back(std::move(edge));
 }
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"SceneDependencyGraph"},{"SceneManager"});
}
}