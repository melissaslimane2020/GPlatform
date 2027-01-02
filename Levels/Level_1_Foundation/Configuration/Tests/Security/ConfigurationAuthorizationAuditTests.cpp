#include "GPlatform/Configuration/ConfigurationService.hpp"
#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include "GPlatform/Configuration/ConfigurationSecretProtector.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
using namespace GPlatform::Configuration;
class UnattestedPermissivePolicy final : public ConfigurationPolicy {
public:
 bool Authorize(const ConfigurationAuthorizationRequest&) const noexcept override { return true; }
};
int main(){
 const auto auditDirectory=std::filesystem::temp_directory_path()/"gplatform-authorization-audit-service";
 assert(Platform::PreparePrivateDirectory(auditDirectory));
 {
  ConfigurationService failClosedService;
  auto customPermissive=std::make_shared<UnattestedPermissivePolicy>();
  assert(!customPermissive->IsFailClosed());
  assert(failClosedService.SetPolicyProvider(customPermissive));
  auto capabilityAudit=CreateFileConfigurationAuditStore((auditDirectory/"capability-audit.log").string());
  assert(capabilityAudit&&failClosedService.SetAuditStore(capabilityAudit));
  assert(!failClosedService.EnableProductionMode());
 }
 const auto path=auditDirectory/"gplatform_authorization_audit_service.log";
 std::error_code ec;std::filesystem::remove(path,ec);
 auto protector=CreatePlatformSecretProtector();
 assert(protector);
 auto authenticator=std::make_shared<ConfigurationAuthenticator>(
     (auditDirectory/"production-integrity.key").string(),protector);
 assert(authenticator->Initialize());
 auto primaryStore=CreateFileConfigurationStore(
     (auditDirectory/"production-primary.gpc").string(),{},protector,authenticator);
 ConfigurationService service(primaryStore);
 auto backupRepository=std::make_shared<ConfigurationBackupRepository>(
     (auditDirectory/"production-backups").string(),3,protector,authenticator);
 assert(service.SetBackupRepository(backupRepository));
 auto policy=std::make_shared<RoleBasedConfigurationPolicy>(std::vector<RoleBasedConfigurationPolicy::Rule>{
  {"operator",ConfigurationPermission::Write,"*","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Apply,"*","org-a","tenant-a",true},
  {"writer",ConfigurationPermission::Write,"renderer.*","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Read,"*","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::ReadAudit,"$audit","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::ExportAudit,"$audit","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::RevealSecret,"service.token","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Erase,"service.token","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Manage,"$audit","org-a","tenant-a",true},
  {"operator",ConfigurationPermission::Import,"$profiles/import","org-a","tenant-a",true}
 });
 assert(policy->IsFailClosed());
 assert(service.SetPolicyProvider(policy));
 auto audit=CreateFileConfigurationAuditStore(path.string());assert(audit);assert(service.SetAuditStore(audit));
 ConfigurationContext context;context.organization="org-a";context.tenant="tenant-a";assert(service.SetContext(context));
 ConfigurationRule secretRule;secretRule.path=ConfigurationPath::Parse("service.token").Value();secretRule.expected_type="string";secretRule.sensitivity=ConfigurationSensitivity::Sensitive;secretRule.owner="Security";secretRule.category="Security";secretRule.description="Service credential.";assert(service.Define(secretRule));
 ConfigurationRule backendRule;backendRule.path=ConfigurationPath::Parse("renderer.backend").Value();backendRule.expected_type="string";backendRule.owner="Rendering";backendRule.category="Rendering";backendRule.description="Rendering backend.";assert(service.Define(backendRule));
 ConfigurationRule modeRule;modeRule.path=ConfigurationPath::Parse("renderer.mode").Value();modeRule.expected_type="string";modeRule.allowed_values={"safe","fast"};modeRule.owner="Rendering";modeRule.category="Rendering";modeRule.description="Renderer quality mode.";assert(service.Define(modeRule));
 assert(service.SetRejectUnknownKeys(true));
 auto profileStore=std::make_shared<ConfigurationProfileStore>(CreateMemoryConfigurationStore());assert(service.AttachProfileStore(profileStore));
 assert(service.EnableProductionMode());
 ConfigurationPrincipal operatorPrincipal;operatorPrincipal.subject="operator-1";operatorPrincipal.organization="org-a";operatorPrincipal.tenant="tenant-a";operatorPrincipal.roles={"operator"};operatorPrincipal.correlation_id="request-123";
 ConfigurationPrincipal deniedPrincipal;deniedPrincipal.subject="viewer-1";deniedPrincipal.organization="org-a";deniedPrincipal.tenant="tenant-a";deniedPrincipal.roles={"viewer"};deniedPrincipal.correlation_id="request-viewer";
 ConfigurationPrincipal writerPrincipal;writerPrincipal.subject="writer-1";writerPrincipal.organization="org-a";writerPrincipal.tenant="tenant-a";writerPrincipal.roles={"writer"};writerPrincipal.correlation_id="request-writer";
 auto key=ConfigurationPath::Parse("renderer.backend").Value();
 assert(service.Set(key,"vulkan",operatorPrincipal));
 const auto importFile=std::filesystem::temp_directory_path()/"gplatform_profile_preview.cfg";
 {std::ofstream out(importFile);out<<"renderer.mode = fast\n";}
 auto preview=service.PreviewProfileImport(importFile,"preview-profile",operatorPrincipal);assert(preview);assert(!preview.Value().changes.empty());assert(!profileStore->Find("preview-profile"));
 ConfigurationSchema concurrentSchema;ConfigurationRule concurrentRule;concurrentRule.path=ConfigurationPath::Parse("renderer.mode").Value();concurrentRule.expected_type="string";concurrentRule.allowed_values={"safe","fast"};assert(concurrentSchema.AddRule(concurrentRule));assert(concurrentSchema.SetRejectUnknownKeys(true));
 ConfigurationProfile intervening;intervening.name="intervening";intervening.source="concurrent-test";intervening.values.emplace("renderer.mode","safe");
 assert(profileStore->Put(intervening,concurrentSchema,context));
 assert(!service.CommitProfileImport(preview.Value().preview_id,preview.Value().base_revision,operatorPrincipal));
 auto freshPreview=service.PreviewProfileImport(importFile,"preview-profile",operatorPrincipal);assert(freshPreview);
 assert(service.CommitProfileImport(freshPreview.Value().preview_id,freshPreview.Value().base_revision,operatorPrincipal));assert(profileStore->Find("preview-profile"));
 auto secretPath=ConfigurationPath::Parse("service.token").Value();assert(service.SetSecret(secretPath,"do-not-log-this",operatorPrincipal));assert(service.GetSecret(secretPath,operatorPrincipal));
 assert(!service.Set(key,"unsafe",deniedPrincipal));assert(!service.Set(key,"blocked-by-apply",writerPrincipal));ConfigurationPrincipal crossTenant=operatorPrincipal;crossTenant.subject="cross-tenant";crossTenant.tenant="tenant-b";assert(!service.Set(key,"cross-tenant-write",crossTenant));ConfigurationPrincipal noCorrelation=operatorPrincipal;noCorrelation.subject="no-correlation";noCorrelation.correlation_id.clear();assert(!service.Set(key,"no-correlation-write",noCorrelation));
 const auto secretImportFile=auditDirectory/"secret-profile.cfg";{std::ofstream output(secretImportFile);output<<"service.token = profile-secret-leak\n";}
 assert(!service.PreviewProfileImport(secretImportFile,"secret-profile",operatorPrincipal));
 assert(!profileStore->Find("secret-profile"));
 auto events=service.QueryAudit(operatorPrincipal);assert(events);assert(events.Value().size()==14);
 assert(events.Value()[0].result==ConfigurationAuditResult::Allowed);
 assert(events.Value()[1].result==ConfigurationAuditResult::Succeeded);
 assert(events.Value()[2].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[3].result==ConfigurationAuditResult::Failed);assert(events.Value()[4].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[5].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[6].result==ConfigurationAuditResult::Allowed);assert(events.Value()[7].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[8].result==ConfigurationAuditResult::Succeeded);assert(events.Value()[9].result==ConfigurationAuditResult::Denied);assert(events.Value()[10].result==ConfigurationAuditResult::Denied);assert(events.Value()[11].result==ConfigurationAuditResult::Denied);assert(events.Value()[12].result==ConfigurationAuditResult::Denied);assert(events.Value()[13].result==ConfigurationAuditResult::Failed);
 for(const auto& event:events.Value()){assert(!event.resource.empty());assert(event.principal=="operator-1"||event.principal=="viewer-1"||event.principal=="writer-1"||event.principal=="cross-tenant"||event.principal=="no-correlation");if(event.principal=="operator-1")assert(event.correlation_id=="request-123");if(event.principal=="no-correlation")assert(event.correlation_id.empty());}
 auto exported=service.ExportAudit(operatorPrincipal);assert(exported);assert(exported.Value().find("vulkan")==std::string::npos);assert(exported.Value().find("do-not-log-this")==std::string::npos);assert(exported.Value().find("profile-secret-leak")==std::string::npos);
 assert(!service.QueryAudit(deniedPrincipal));
 ConfigurationPrincipal noSubject=operatorPrincipal;noSubject.subject.clear();noSubject.correlation_id="request-no-subject";
 assert(!service.Set(key,"missing-principal-subject",noSubject));
 assert(!service.SetSecret(secretPath,ConfigurationValue("legacy-secret-bypass"),"operator"));
 assert(!service.GetSecret(secretPath,"operator"));
 assert(!service.EraseSecret(secretPath,"operator"));
 assert(!service.GetSecret(secretPath,deniedPrincipal));
 assert(!service.EraseSecret(secretPath,deniedPrincipal));
 assert(service.EraseSecret(secretPath,operatorPrincipal));
 assert(!service.GetSecret(secretPath,operatorPrincipal));
 auto secretAuthorizationEvents=service.QueryAudit(operatorPrincipal);assert(secretAuthorizationEvents);
 assert(secretAuthorizationEvents.Value().size()==25);
 auto secretAuthorizationExport=service.ExportAudit(operatorPrincipal);assert(secretAuthorizationExport);
 assert(secretAuthorizationExport.Value().find("do-not-log-this")==std::string::npos&&secretAuthorizationExport.Value().find("legacy-secret-bypass")==std::string::npos);
 std::filesystem::remove(path,ec);std::filesystem::remove(importFile,ec);std::filesystem::remove(secretImportFile,ec);return 0;
}
