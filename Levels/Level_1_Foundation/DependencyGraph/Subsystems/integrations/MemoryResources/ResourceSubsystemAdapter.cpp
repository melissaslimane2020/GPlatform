#include "ResourceSubsystemAdapter.hpp"
#include <string>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
ResourceSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Scene::WorldResourceOwnership& resources) {
 using namespace GPlatform::DependencyGraph;
 const auto stats=resources.Stats();Node n;n.id="memory/world-resource-ownership";n.kind="resource-ownership";n.label="World resource ownership";n.version="1.0.0";
 n.source={"MemoryResources","WorldResourceOwnership",""};
 n.properties["owned_resources"]=std::to_string(stats.ownedResources);
 n.properties["active_leases"]=std::to_string(stats.activeLeases);
 n.properties["pending_release_resources"]=std::to_string(stats.pendingReleaseResources);
 return DomainGraphAdapter::Publish(store,std::move(n));
}
}