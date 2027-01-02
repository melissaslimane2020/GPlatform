#include "PluginSubsystemAdapter.hpp"
#include "DomainGraphAdapter.hpp"
#include <string>
#include <set>
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
PluginSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const Runtime::RuntimePluginManager& manager) {
 using namespace GPlatform::DependencyGraph;
 return PublishInventory(store,manager.LoadedPlugins());
}
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
PluginSubsystemAdapter::PublishInventory(GPlatform::DependencyGraph::SnapshotStore& store,const std::vector<Runtime::RuntimePluginInfo>& plugins) {
 using namespace GPlatform::DependencyGraph;
 std::set<std::string> loadedIds;for(const auto& plugin:plugins){if(plugin.id.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Loaded plugin has no stable ID"));if(!loadedIds.insert(plugin.id).second)return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::AlreadyExists,"Runtime plugin inventory contains duplicate IDs",plugin.id));}for(const auto& plugin:plugins)for(const auto& dependency:plugin.dependencies)if(!loadedIds.contains(dependency))return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::NotFound,"Loaded plugin declares a dependency absent from runtime inventory",plugin.id+" -> "+dependency));std::vector<Node> nodes;std::vector<Edge> edges;
 Node managerNode;managerNode.id="plugin-manager/runtime";managerNode.kind="plugin-manager";managerNode.label="Runtime plugin manager";managerNode.source={"RuntimePluginManager","runtime-inventory",""};
 managerNode.properties["loaded_count"]=std::to_string(plugins.size());nodes.push_back(std::move(managerNode));
 for(const auto& plugin:plugins){
  if(plugin.id.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Loaded plugin has no stable ID"));
  Node n;n.id="plugin/"+plugin.id;n.kind="runtime-plugin";n.label=plugin.name;n.version=std::to_string(plugin.versionMajor)+"."+std::to_string(plugin.versionMinor)+"."+std::to_string(plugin.versionPatch);
  n.source={"RuntimePluginManager",plugin.id,n.version};
  n.properties["healthy"]=plugin.healthy?"true":"false";
  n.properties["capabilities"]=std::to_string(static_cast<std::uint64_t>(plugin.capabilities));
  n.properties["library_path"]=plugin.libraryPath.generic_string();n.properties["last_error"]=plugin.lastError;
  n.properties["dependency_count"]=std::to_string(plugin.dependencies.size());
  Edge managed;managed.id="plugin-manager/contains/"+plugin.id;managed.from="plugin-manager/runtime";managed.to=n.id;managed.type=EdgeType::Contains;managed.source={"RuntimePluginManager",plugin.id,n.version};managed.reason="Runtime plugin manager currently owns this loaded plugin.";edges.push_back(std::move(managed));
  for(const auto& dependency:plugin.dependencies){Edge edge;edge.id=n.id+".requires."+dependency;edge.from=n.id;edge.to="plugin/"+dependency;edge.type=EdgeType::Requires;edge.source={"RuntimePluginManager",plugin.id,n.version};edge.reason="Declared by the runtime plugin ABI descriptor.";edges.push_back(std::move(edge));}
  nodes.push_back(std::move(n));
 }
 return DomainGraphAdapter::PublishBatch(store,std::move(nodes),std::move(edges),std::nullopt,{"RuntimePluginManager"},{"RuntimePluginManager"});
}
}