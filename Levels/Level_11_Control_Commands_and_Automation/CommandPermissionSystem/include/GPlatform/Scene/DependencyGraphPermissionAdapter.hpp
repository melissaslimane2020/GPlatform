#pragma once
#include "GPlatform/Scene/CommandPermissionSystem.hpp"
#include "GPlatform/DependencyGraph/SourceTrust.hpp"
namespace GPlatform::Scene {
class DependencyGraphPermissionAdapter final {
 static bool Allowed(const CommandPermissionContext& context,CommandPermission permission,CommandPermission rolePermissions)noexcept{
  const auto bit=static_cast<std::uint32_t>(permission);
  const auto denied=static_cast<std::uint32_t>(context.denied);
  const auto granted=static_cast<std::uint32_t>(context.granted);
  const auto role=static_cast<std::uint32_t>(rolePermissions);
  return (denied&bit)==0&&((granted|role)&bit)!=0;
 }
 static CommandPermission RolePermissions(CommandRole role)noexcept{
  switch(role){
   case CommandRole::Viewer:return CommandPermission::None;
   case CommandRole::Editor:return CommandPermission::RenameEntity|CommandPermission::TransformEntity;
   case CommandRole::Builder:return CommandPermission::RenameEntity|CommandPermission::TransformEntity|CommandPermission::CreateEntity;
   case CommandRole::Administrator:return CommandPermission::All;
  }
  return CommandPermission::None;
 }
public:
 // Call only with a CommandPermissionContext produced by the authenticated application session.
 static GPlatform::DependencyGraph::GraphPrincipal Resolve(const CommandPermissionContext& context){
  using namespace GPlatform::DependencyGraph;
  GraphPrincipal principal;principal.id=context.subjectId;if(principal.id.empty()||static_cast<unsigned>(context.role)>static_cast<unsigned>(CommandRole::Administrator))return principal;
  principal.permissions.insert(GraphPermission::Read);
  const auto role=RolePermissions(context.role);
  if(Allowed(context,CommandPermission::CreateEntity,role))principal.permissions.insert(GraphPermission::Ingest);
  if(Allowed(context,CommandPermission::RenameEntity,role)||Allowed(context,CommandPermission::TransformEntity,role))principal.permissions.insert(GraphPermission::Modify);
  const auto allDenied=static_cast<std::uint32_t>(CommandPermission::RenameEntity)|static_cast<std::uint32_t>(CommandPermission::TransformEntity)|static_cast<std::uint32_t>(CommandPermission::CreateEntity);
  const auto denied=static_cast<std::uint32_t>(context.denied);
  if(context.role==CommandRole::Administrator&&(denied&allDenied)==0){principal.permissions.insert(GraphPermission::Approve);principal.permissions.insert(GraphPermission::Export);}
  return principal;
 }
};
}
