#pragma once
#include "../DomainGraphAdapter.hpp"
#include "GPlatform/Scene/WorldResourceOwnership.hpp"
#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"
namespace GPlatform::Subsystems::Integrations {
class ResourceSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Scene::WorldResourceOwnership&);
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> PublishAssets(
  GPlatform::DependencyGraph::SnapshotStore&,const GPlatform::Resources::SnapshotAssetDependencyGraph&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}