#include "PlatformSubsystemAdapter.hpp"
namespace GPlatform::Subsystems::Integrations {
GPlatform::DependencyGraph::Result<GPlatform::DependencyGraph::SnapshotPtr>
PlatformSubsystemAdapter::Publish(GPlatform::DependencyGraph::SnapshotStore& store,const GPlatform::DependencyGraph::Context& context) {
 using namespace GPlatform::DependencyGraph;
 if(context.platform.empty())return GPlatform::DependencyGraph::Result<SnapshotPtr>::Failure(detail::MakeError(GPlatform::DependencyGraph::ErrorCode::InvalidArgument,"Platform context must identify a target platform"));
 Node n;n.id="platform/"+context.platform;n.kind="platform";n.label=context.platform;
 n.source={"PlatformContext",context.platform,context.architecture};
 n.properties["architecture"]=context.architecture;n.properties["build_configuration"]=context.build_configuration;
 n.properties["runtime_environment"]=context.runtime_environment;
 n.properties["project"]=context.project;
 for(const auto& feature:context.features)n.properties["feature."+feature]="enabled";
 for(const auto& capability:context.capabilities)n.properties["capability."+capability]="available";
 for(const auto& [key,value]:context.properties)n.properties["context."+key]=value;
 return DomainGraphAdapter::Publish(store,std::move(n),context);
}
}