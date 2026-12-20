#pragma once
#include "DomainGraphAdapter.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
namespace GPlatform::Subsystems::Integrations {
class SceneSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Scene::SceneManager&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}