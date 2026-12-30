#include "Engine/Configuration/GPlatformConfigurationAdapter.hpp"
#include "GPlatform/Configuration/ConfigurationAudit.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <filesystem>
using namespace Engine;
using namespace GPlatform::Configuration;
int main(){
 ConfigurationService service;ConfigurationContext context;context.organization="engine-org";context.tenant="engine-tenant";assert(service.SetContext(context));
 ConfigurationRule scale;scale.path=ConfigurationPath::Parse("engine.render.scale").Value();scale.expected_type="double";scale.owner="EngineRuntime";scale.category="Rendering";scale.description="Runtime render scale.";assert(service.Define(scale));
 ConfigurationRule vsync;vsync.path=ConfigurationPath::Parse("engine.render.vsync").Value();vsync.expected_type="boolean";vsync.owner="EngineRuntime";vsync.category="Rendering";vsync.description="Runtime vertical synchronization.";assert(service.Define(vsync));
 assert(service.SetRejectUnknownKeys(true));
 auto policy=std::make_shared<RoleBasedConfigurationPolicy>(std::vector<RoleBasedConfigurationPolicy::Rule>{
  {"runtime",ConfigurationPermission::Read,"engine.render.*","engine-org","engine-tenant",true},
  {"runtime",ConfigurationPermission::Write,"engine.render.*","engine-org","engine-tenant",true},
  {"runtime",ConfigurationPermission::Apply,"engine.render.*","engine-org","engine-tenant",true}
 });assert(service.SetPolicyProvider(policy));
 const auto directory=std::filesystem::temp_directory_path()/"gplatform-engine-config-adapter";assert(Platform::PreparePrivateDirectory(directory));
 auto audit=CreateFileConfigurationAuditStore((directory/"audit.log").string());assert(service.SetAuditStore(audit));assert(service.EnableProductionMode());
 ConfigurationPrincipal principal;principal.subject="engine-runtime";principal.organization="engine-org";principal.tenant="engine-tenant";principal.roles={"runtime"};principal.correlation_id="runtime-request";
 assert(service.Set(ConfigurationPath::Parse("engine.render.scale").Value(),1.25,principal));
 assert(service.Set(ConfigurationPath::Parse("engine.render.vsync").Value(),true,principal));
 GPlatformConfigurationAdapter adapter(service,principal);
 const std::vector<ConfigurationBinding> bindings{
  {"render.scale",ConfigurationPath::Parse("engine.render.scale").Value(),ConfigurationBindingKind::Real},
  {"render.vsync",ConfigurationPath::Parse("engine.render.vsync").Value(),ConfigurationBindingKind::Boolean}
 };
 ConfigStore engineConfig;assert(adapter.Pull(engineConfig,bindings));
 auto scaleText=engineConfig.get_string("render.scale");assert(scaleText&&scaleText.value()=="1.250000");
 auto vsyncValue=engineConfig.get_boolean("render.vsync");assert(vsyncValue&&vsyncValue.value());
 assert(engineConfig.set("render.scale","2.5"));assert(engineConfig.set("render.vsync","false"));assert(adapter.Push(engineConfig,bindings));
 auto scaleValue=service.GetAuthorized(ConfigurationPath::Parse("engine.render.scale").Value(),principal);
 auto vsyncAfter=service.GetAuthorized(ConfigurationPath::Parse("engine.render.vsync").Value(),principal);
 assert(scaleValue&&std::get<double>(scaleValue.Value().Data())==2.5);
 assert(vsyncAfter&&!std::get<bool>(vsyncAfter.Value().Data()));
 ConfigStore invalid=engineConfig;assert(invalid.set("render.vsync","sometimes"));assert(!adapter.Push(invalid,bindings));
 auto stillFalse=service.GetAuthorized(ConfigurationPath::Parse("engine.render.vsync").Value(),principal);
 assert(stillFalse&&!std::get<bool>(stillFalse.Value().Data()));
 std::error_code ec;std::filesystem::remove_all(directory,ec);return 0;
}
