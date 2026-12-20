#include "RendererSubsystemAdapter.hpp"
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
RendererSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Renderer::D3D11RuntimeRenderer& renderer) {
 using namespace GPlatform::DependencyGraph;
 Node n;n.id="renderer/d3d11-runtime";n.kind="renderer";n.label="Direct3D 11 runtime renderer";n.version="1.0.0";
 n.source={"RuntimeRenderer","D3D11RuntimeRenderer",""};
 n.properties["ready"]=renderer.IsReady()?"true":"false";
 n.properties["backend"]="Direct3D11";
 return DomainGraphAdapter::Publish(store,std::move(n));
}
}