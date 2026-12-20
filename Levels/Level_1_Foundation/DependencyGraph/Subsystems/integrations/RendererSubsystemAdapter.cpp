#include "RendererSubsystemAdapter.hpp"
#include "DomainGraphAdapter.hpp"
#include <set>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
RendererSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Renderer::D3D11RuntimeRenderer& renderer) {
 using namespace GPlatform::DependencyGraph;
 std::vector<Node> nodes;std::vector<Edge> edges;
 Node n;n.id="renderer/d3d11-runtime";n.kind="renderer";n.label="Direct3D 11 runtime renderer";
 n.source={"RuntimeRenderer","D3D11RuntimeRenderer",""};
 n.properties["ready"]=renderer.IsReady()?"true":"false";n.properties["backend"]="Direct3D11";
 const auto assets=renderer.AssetDependencyIds();n.properties["asset_dependency_count"]=std::to_string(assets.size());nodes.push_back(std::move(n));
 std::set<std::string> emitted;
 for(const auto& assetId:assets){
  if(assetId.empty()||!emitted.insert(assetId).second)continue;
  Node asset;asset.id="render-asset/"+assetId;asset.kind="render-asset-dependency";asset.label=assetId;asset.source={"RuntimeAssetResolver",assetId,""};
  asset.properties["failed"]=renderer.IsAssetDependencyFailed(assetId)?"true":"false";asset.properties["pending"]=renderer.IsAssetDependencyPending(assetId)?"true":"false";nodes.push_back(std::move(asset));
  Edge edge;edge.id="renderer-asset/"+assetId;edge.from="renderer/d3d11-runtime";edge.to="render-asset/"+assetId;edge.type=EdgeType::Uses;edge.source={"RuntimeAssetResolver",assetId,""};edge.reason="Renderer runtime asset resolver tracks this asset dependency.";edges.push_back(std::move(edge));
 }
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"RuntimeAssetResolver"},{"RuntimeRenderer","RuntimeAssetResolver"});
}
}