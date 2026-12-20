#pragma once
#include "../DomainGraphAdapter.hpp"
#include "GPlatform/Scene/WorldResourceOwnership.hpp"
namespace GPlatform::Subsystems::Integrations {
class ResourceSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Scene::WorldResourceOwnership&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}