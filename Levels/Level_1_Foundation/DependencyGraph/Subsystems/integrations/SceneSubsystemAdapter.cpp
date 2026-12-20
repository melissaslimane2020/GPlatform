#include "SceneSubsystemAdapter.hpp"
#include <string>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
SceneSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Scene::Scene& scene) {
 using namespace GPlatform::DependencyGraph;
 if(scene.id.empty())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Scene has no stable ID"));
 Node n;n.id="scene/"+scene.id;n.kind="scene";n.label=scene.id;n.version="1.0.0";
 n.source={"SceneManager",scene.id,""};
 n.properties["dirty"]=scene.dirty?"true":"false";
 n.properties["entity_count"]=std::to_string(scene.world.EntityCount());
 n.properties["unknown_component_records"]=std::to_string(scene.unknownComponentRecords.size());
 return DomainGraphAdapter::Publish(store,std::move(n));
}
}