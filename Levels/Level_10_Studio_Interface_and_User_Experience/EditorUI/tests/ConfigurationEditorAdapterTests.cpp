#include "GPlatform/Editor/ConfigurationEditorAdapter.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::Configuration;
int main(){
 ConfigurationService service;ConfigurationContext context;context.organization="studio";context.tenant="project-a";assert(service.SetContext(context));
 ConfigurationRule quality;quality.path=ConfigurationPath::Parse("editor.render.quality").Value();quality.expected_type="string";quality.owner="Editor";quality.category="Rendering";quality.description="Rendering quality preset.";assert(service.Define(quality));
 ConfigurationRule secret;secret.path=ConfigurationPath::Parse("editor.secret").Value();secret.expected_type="string";secret.sensitivity=ConfigurationSensitivity::Sensitive;secret.owner="Editor";secret.category="Security";secret.description="Private editor token.";assert(service.Define(secret));
 assert(service.SetRejectUnknownKeys(true));
 auto policy=std::make_shared<RoleBasedConfigurationPolicy>(std::vector<RoleBasedConfigurationPolicy::Rule>{
  {"editor",ConfigurationPermission::Read,"editor.*","studio","project-a",true},
  {"editor",ConfigurationPermission::Write,"editor.*","studio","project-a",true},
  {"editor",ConfigurationPermission::Apply,"editor.*","studio","project-a",true},
  {"editor",ConfigurationPermission::RevealSecret,"editor.secret","studio","project-a",true},
  {"editor",ConfigurationPermission::ReadAudit,"$audit","studio","project-a",true},
  {"writer",ConfigurationPermission::Write,"editor.render.quality","studio","project-a",true},
  {"writer",ConfigurationPermission::Apply,"editor.render.quality","studio","project-a",true}
 });assert(service.SetPolicyProvider(policy));
 const auto directory=std::filesystem::temp_directory_path()/"gplatform-editor-config-adapter";assert(Platform::PreparePrivateDirectory(directory));
 assert(service.SetAuditStore(CreateFileConfigurationAuditStore((directory/"audit.log").string())));
 assert(service.EnableProductionMode());
 ConfigurationPrincipal principal;principal.subject="editor-user";principal.organization="studio";principal.tenant="project-a";principal.roles={"editor"};principal.correlation_id="editor-request";
 assert(service.Set(ConfigurationPath::Parse("editor.render.quality").Value(),"high",principal));
 assert(service.SetSecret(ConfigurationPath::Parse("editor.secret").Value(),"private-value",principal));
 GPlatform::Editor::ConfigurationEditorAdapter adapter(service,principal);
 auto entries=adapter.Search("render");assert(entries&&entries.Value().size()==1);assert(entries.Value()[0].owner=="Editor");
 auto current=adapter.Read(ConfigurationPath::Parse("editor.render.quality").Value());assert(current&&std::get<std::string>(current.Value().Data())=="high");
 assert(adapter.Write(ConfigurationPath::Parse("editor.render.quality").Value(),"ultra"));
 ConfigurationPrincipal writeOnly=principal;writeOnly.subject="editor-write-only";writeOnly.roles={"writer"};writeOnly.correlation_id="editor-write-only-request";
 GPlatform::Editor::ConfigurationEditorAdapter writeOnlyAdapter(service,writeOnly);
 auto hiddenEntries=writeOnlyAdapter.Search();assert(hiddenEntries&&hiddenEntries.Value().empty());
 assert(writeOnlyAdapter.Write(ConfigurationPath::Parse("editor.render.quality").Value(),"medium"));
 auto revealed=adapter.RevealSecret(ConfigurationPath::Parse("editor.secret").Value());assert(revealed);
 auto audit=adapter.Audit();assert(audit&&!audit.Value().empty());
 for(const auto& event:audit.Value())assert(event.resource!="private-value"&&event.reason!="private-value");
 std::error_code ec;std::filesystem::remove_all(directory,ec);return 0;
}
