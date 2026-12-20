#pragma once
#include "DomainGraphAdapter.hpp"
#include "GPlatform/Renderer/D3D11RuntimeRenderer.hpp"
namespace GPlatform::Subsystems::Integrations {
class RendererSubsystemAdapter final {
public:
 static GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr> Publish(
  GPlatform::DependencyGraph::SnapshotStore&,const Renderer::D3D11RuntimeRenderer&);
 static Result<void> Register(SubsystemRegistry& r,SubsystemDescriptor d){return r.Register(std::move(d));}
};
}