#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::Configuration;
int main(){
 const auto path=std::filesystem::temp_directory_path()/"gplatform_authorization_audit_service.log";
 std::error_code ec;std::filesystem::remove(path,ec);
 ConfigurationService service;
 auto policy=std::make_shared<RoleBasedConfigurationPolicy>(std::vector<RoleBasedConfigurationPolicy::Rule>{
  {"operator",ConfigurationPermission::Write,"*","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Read,"*","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::ReadAudit,"$audit","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::ExportAudit,"$audit","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::RevealSecret,"service.token","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Manage,"$audit","org-a","tenant-a",true}
 });
 assert(service.SetPolicyProvider(policy));
 auto audit=CreateFileConfigurationAuditStore(path.string());assert(audit);assert(service.SetAuditStore(audit));
 ConfigurationContext context;context.organization="org-a";context.tenant="tenant-a";assert(service.SetContext(context));
 ConfigurationRule secretRule;secretRule.path=ConfigurationPath::Parse("service.token").Value();secretRule.expected_type="string";secretRule.sensitivity=ConfigurationSensitivity::Sensitive;secretRule.owner="Security";secretRule.category="Security";secretRule.description="Service credential.";assert(service.Define(secretRule));
 assert(service.EnableProductionMode());
 ConfigurationPrincipal operatorPrincipal;operatorPrincipal.subject="operator-1";operatorPrincipal.organization="org-a";operatorPrincipal.tenant="tenant-a";operatorPrincipal.roles={"operator"};
 ConfigurationPrincipal deniedPrincipal;deniedPrincipal.subject="viewer-1";deniedPrincipal.organization="org-a";deniedPrincipal.tenant="tenant-a";deniedPrincipal.roles={"viewer"};
 auto key=ConfigurationPath::Parse("renderer.backend").Value();
 assert(service.Set(key,"vulkan",operatorPrincipal));
 auto secretPath=ConfigurationPath::Parse("service.token").Value();assert(service.SetSecret(secretPath,"do-not-log-this",operatorPrincipal));assert(service.GetSecret(secretPath,operatorPrincipal));
 assert(!service.Set(key,"unsafe",deniedPrincipal));
 auto events=service.QueryAudit(operatorPrincipal);assert(events);assert(events.Value().size()==6);
 assert(events.Value()[0].result==ConfigurationAuditResult::Allowed);
 assert(events.Value()[1].result==ConfigurationAuditResult::Succeeded);
 assert(events.Value()[2].result==ConfigurationAuditResult::Allowed);assert(events.Value()[3].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[4].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[5].result==ConfigurationAuditResult::Denied);
 for(const auto& event:events.Value()){assert(!event.resource.empty());assert(event.principal!="");}
 auto exported=service.ExportAudit(operatorPrincipal);assert(exported);assert(exported.Value().find("vulkan")==std::string::npos);assert(exported.Value().find("do-not-log-this")==std::string::npos);
 assert(!service.QueryAudit(deniedPrincipal));
 std::filesystem::remove(path,ec);return 0;
}
