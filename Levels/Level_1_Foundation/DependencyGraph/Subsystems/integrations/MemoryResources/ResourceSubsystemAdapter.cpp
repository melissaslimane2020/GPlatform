#include "ResourceSubsystemAdapter.hpp"
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
ResourceSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Scene::WorldResourceOwnership& resources) {
 using namespace GPlatform::DependencyGraph;
 const auto stats=resources.Stats();const auto records=resources.SnapshotEntries();
 std::vector<Node> nodes;std::vector<Edge> edges;std::set<std::uint64_t> worlds;
 Node summary;summary.id="memory/world-resource-ownership";summary.kind="resource-ownership";summary.label="World resource ownership";
 summary.source={"MemoryResources","WorldResourceOwnership",""};
 summary.properties["owned_resources"]=std::to_string(stats.ownedResources);
 summary.properties["active_leases"]=std::to_string(stats.activeLeases);
 summary.properties["pending_release_resources"]=std::to_string(stats.pendingReleaseResources);
 nodes.push_back(std::move(summary));
 for(const auto& record:records){
  worlds.insert(record.ownerWorld);
  Node resource;resource.id="resource/"+record.key;resource.kind="resource-instance";resource.label=record.key;resource.source={"MemoryResources",record.key,""};
  resource.properties["resource_type"]=record.resourceType;resource.properties["owner_world"]=std::to_string(record.ownerWorld);
  resource.properties["leases"]=std::to_string(record.leases);resource.properties["owner_active"]=record.ownerActive?"true":"false";
  nodes.push_back(std::move(resource));
  Edge inventory;inventory.id="resource-inventory/"+record.key;inventory.from="memory/world-resource-ownership";inventory.to="resource/"+record.key;inventory.type=EdgeType::Contains;inventory.source={"MemoryResources",record.key,""};inventory.reason="Resource ownership inventory entry.";edges.push_back(std::move(inventory));
  Edge ownership;ownership.id="world-resource/"+std::to_string(record.ownerWorld)+"/"+record.key;ownership.from="world/"+std::to_string(record.ownerWorld);ownership.to="resource/"+record.key;ownership.type=EdgeType::Contains;ownership.source={"WorldResourceOwnership",record.key,""};ownership.reason="World owns this resource until release and outstanding leases complete.";edges.push_back(std::move(ownership));
 }
 for(const auto worldId:worlds){Node world;world.id="world/"+std::to_string(worldId);world.kind="world";world.label="World "+std::to_string(worldId);world.source={"WorldResourceOwnership",std::to_string(worldId),""};nodes.push_back(std::move(world));}
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"MemoryResources","WorldResourceOwnership"},{"MemoryResources","WorldResourceOwnership"});
}
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
ResourceSubsystemAdapter::PublishAssets(GPlatform::DependencyGraph::SnapshotStore& store,const GPlatform::Resources::SnapshotAssetDependencyGraph& sourceGraph) {
 using namespace GPlatform::DependencyGraph;
 if(!sourceGraph.Valid())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Asset dependency graph is invalid",sourceGraph.error));
 if(sourceGraph.genericNodes.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Asset dependency graph has no canonical generic nodes"));
 auto key=[](const GPlatform::Resources::SnapshotGenericDependencyIdentity& identity){return "asset/"+std::to_string(identity.resourceType.size())+":"+identity.resourceType+"/"+std::to_string(identity.assetId.size())+":"+identity.assetId+"/"+std::to_string(identity.variant.size())+":"+identity.variant;};
 std::vector<Node> nodes;std::vector<Edge> edges;nodes.reserve(sourceGraph.genericNodes.size());edges.reserve(sourceGraph.genericEdges.size());
 for(const auto& identity:sourceGraph.genericNodes){
  if(identity.resourceType.empty()||identity.assetId.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Asset dependency node identity is incomplete",identity.assetId));
  Node node;node.id=key(identity);node.kind="asset:"+identity.resourceType;node.label=identity.assetId;node.source={"AssetRegistry",key(identity),std::to_string(sourceGraph.snapshotGeneration)};
  node.properties["variant"]=identity.variant;node.properties["snapshot_generation"]=std::to_string(sourceGraph.snapshotGeneration);
  for(const auto& typed:sourceGraph.nodes){
   const char* typedKind=typed.kind==GPlatform::Resources::SnapshotAssetKind::Mesh?"mesh":typed.kind==GPlatform::Resources::SnapshotAssetKind::Material?"material":"texture";
   if(typed.assetId==identity.assetId&&typed.variant==identity.variant&&identity.resourceType==typedKind){node.version=std::to_string(typed.assetRevision);node.properties["estimated_cpu_bytes"]=std::to_string(typed.estimatedCpuBytes);break;}
  }
  nodes.push_back(std::move(node));
 }
 for(const auto& dependency:sourceGraph.genericEdges){
  Edge edge;edge.id="asset-dependency/"+key(dependency.parent)+"->"+key(dependency.dependency);edge.from=key(dependency.parent);edge.to=key(dependency.dependency);edge.type=EdgeType::Requires;edge.source={"SnapshotAssetDependencyGraph",dependency.parent.assetId,std::to_string(sourceGraph.snapshotGeneration)};edge.reason="ResourceManagementPipeline snapshot dependency topology.";edges.push_back(std::move(edge));
 }
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"SnapshotAssetDependencyGraph"},{"AssetRegistry"});
}
}