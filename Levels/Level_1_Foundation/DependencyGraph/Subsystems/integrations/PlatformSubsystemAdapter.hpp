#pragma once
#include "DomainGraphAdapter.hpp"
namespace GPlatform::Subsystems::Integrations {
class PlatformSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const GPlatform::DependencyGraph::Context&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}