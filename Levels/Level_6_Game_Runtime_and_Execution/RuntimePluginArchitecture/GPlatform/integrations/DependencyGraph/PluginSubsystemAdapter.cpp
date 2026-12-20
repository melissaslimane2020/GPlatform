#include "PluginSubsystemAdapter.hpp"
#include "DomainGraphAdapter.hpp"
#include <string>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
PluginSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Runtime::RuntimePluginManager& manager) {
 using namespace GPlatform::DependencyGraph;
 std::vector<Node> nodes;std::vector<Edge> edges;
 for(const auto& plugin:manager.LoadedPlugins()){
  if(plugin.id.empty())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::InvalidArgument,"Loaded plugin has no stable ID"));
  Node n;n.id="plugin/"+plugin.id;n.kind="runtime-plugin";n.label=plugin.name;n.version=std::to_string(plugin.versionMajor)+"."+std::to_string(plugin.versionMinor)+"."+std::to_string(plugin.versionPatch);
  n.source={"RuntimePluginManager",plugin.id,n.version};
  n.properties["healthy"]=plugin.healthy?"true":"false";
  n.properties["capabilities"]=std::to_string(static_cast<std::uint64_t>(plugin.capabilities));
  n.properties["library_path"]=plugin.libraryPath.generic_string();n.properties["last_error"]=plugin.lastError;
  nodes.push_back(std::move(n));
 }
 if(nodes.empty())return Result<SnapshotPtr>::Failure(detail::MakeError(ErrorCode::NotFound,"No loaded plugins are available to publish"));
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges));
}
}