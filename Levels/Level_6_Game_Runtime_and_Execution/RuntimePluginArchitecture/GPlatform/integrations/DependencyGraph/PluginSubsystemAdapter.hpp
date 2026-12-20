#pragma once
#include "GPlatform/Subsystems/Subsystems.hpp"
#include "GPlatform/DependencyGraph/Graph.hpp"
#include "GPlatform/Runtime/RuntimePluginManager.hpp"
#include <vector>
namespace GPlatform::Subsystems::Integrations {
class PluginSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Runtime::RuntimePluginManager&);
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> PublishInventory(
  GPlatform::DependencyGraph::SnapshotStore&,const std::vector<Runtime::RuntimePluginInfo>&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}