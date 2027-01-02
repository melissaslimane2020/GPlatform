#include "GPlatform/Configuration/ConfigurationBackupRepository.hpp"
#include "GPlatform/Configuration/ConfigurationSecretProtector.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <string>
#include <filesystem>
#include <algorithm>
#include <chrono>
#include <iostream>
using namespace GPlatform::Configuration;
class TestProtector final:public ConfigurationSecretProtector {
public:
 ConfigurationResult<std::string> Protect(const std::string& value) override {
  static constexpr char hex[]="0123456789abcdef";std::string out="wrapped:";
  for(unsigned char c:value){const auto v=static_cast<unsigned char>(c^0x5au);out.push_back(hex[v>>4]);out.push_back(hex[v&15]);}
  return out;
 }
 ConfigurationResult<std::string> Unprotect(const std::string& value) override {
  if(value.rfind("wrapped:",0)!=0)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Security,"bad wrapper");
  std::string out;const auto hex=value.substr(8);if(hex.size()%2)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Corrupt,"bad hex");
  auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};
  for(std::size_t i=0;i<hex.size();i+=2){int a=digit(hex[i]),b=digit(hex[i+1]);if(a<0||b<0)return ConfigurationResult<std::string>::Failure(ConfigurationErrorCode::Corrupt,"bad hex");out.push_back(static_cast<char>(((a<<4)|b)^0x5a));}
  return out;
 }
};
int main(){
 const auto directory=std::filesystem::temp_directory_path()/("gplatform-versioned-backups-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
 assert(Platform::PreparePrivateDirectory(directory));
 ConfigurationBackupRepository backups(directory.string(),2,std::make_shared<TestProtector>());
 ConfigurationSnapshot first;first.revision=1;first.values={{"renderer.mode","safe"},{"jobs.workers",1},{"service.token","initial-secret"}};first.secret_keys={"service.token"};
 auto b1=backups.CreateSnapshot(first);if(!b1)std::cerr<<"First backup creation failed: "<<b1.Error().message<<" ["<<b1.Error().path<<"]\\n";assert(b1);
 ConfigurationSnapshot second=first;second.revision=2;second.values["renderer.mode"]="fast";second.values["service.token"]="intermediate-secret";
 auto b2=backups.CreateSnapshot(second);if(!b2)std::cerr<<"Second backup creation failed: "<<b2.Error().message<<" ["<<b2.Error().path<<"]\\n";assert(b2);
 ConfigurationSnapshot third=second;third.revision=3;third.values["jobs.workers"]=8;third.values["service.token"]="latest-secret";
 auto b3=backups.CreateSnapshot(third);if(!b3)std::cerr<<"Third backup creation failed: "<<b3.Error().message<<" ["<<b3.Error().path<<"]\\n";assert(b3);
 auto listed=backups.ListSnapshots();assert(listed&&listed.Value().size()==2);assert(listed.Value()[0].revision==3);assert(listed.Value()[1].revision==2);
 ConfigurationSnapshot current;current.revision=4;current.values={{"renderer.mode","custom"},{"jobs.workers",99},{"editor.theme","dark"},{"service.token","current-secret"}};current.secret_keys={"service.token"};
 auto preview=backups.PreviewRestore(b2.Value().id,current,{"renderer.mode"});assert(preview);assert(preview.Value().changes.size()==1);
 auto restored=backups.CommitRestore(preview.Value().preview_id,current);assert(restored);assert(restored.Value().revision==5);
 auto secretPreview=backups.PreviewRestore(b2.Value().id,current,{"service.token"});assert(secretPreview&&secretPreview.Value().changes.size()==1);
 assert(secretPreview.Value().changes[0].redacted);
 assert(secretPreview.Value().changes[0].before==ConfigurationValue("[REDACTED]"));
 assert(secretPreview.Value().changes[0].after==ConfigurationValue("[REDACTED]"));
 auto secretRestored=backups.CommitRestore(secretPreview.Value().preview_id,current);assert(secretRestored);
 assert(secretRestored.Value().values.at("service.token")==ConfigurationValue("intermediate-secret"));
 assert(restored.Value().values.at("renderer.mode")==ConfigurationValue("fast"));
 assert(restored.Value().values.at("jobs.workers")==ConfigurationValue(99));
 assert(restored.Value().values.at("editor.theme")==ConfigurationValue("dark"));
 auto fullPreview=backups.PreviewRestore(b2.Value().id,current);assert(fullPreview);
 auto fullRestore=backups.CommitRestore(fullPreview.Value().preview_id,current);assert(fullRestore);
 assert(fullRestore.Value().values.at("renderer.mode")==ConfigurationValue("fast"));
 assert(fullRestore.Value().values.at("jobs.workers")==ConfigurationValue(1));
 assert(fullRestore.Value().values.at("service.token")==ConfigurationValue("intermediate-secret"));
 auto stalePreview=backups.PreviewRestore(b2.Value().id,current);assert(stalePreview);
 auto advanced=current;advanced.revision=5;assert(!backups.CommitRestore(stalePreview.Value().preview_id,advanced));
 const auto primaryDirectory=directory/"service-primary";assert(Platform::PreparePrivateDirectory(primaryDirectory));
 auto serviceBackups=std::make_shared<ConfigurationBackupRepository>((directory/"service-backups").string(),3);
 ConfigurationService service(CreateFileConfigurationStore((primaryDirectory/"config.gpc").string()));
 assert(service.SetBackupRepository(serviceBackups));
 ConfigurationContext serviceContext;serviceContext.organization="restore-org";serviceContext.tenant="restore-tenant";assert(service.SetContext(serviceContext));
 auto servicePolicy=std::make_shared<RoleBasedConfigurationPolicy>(std::vector<RoleBasedConfigurationPolicy::Rule>{
  {"operator",ConfigurationPermission::Read,"renderer.backend","restore-org","restore-tenant",true},
  {"operator",ConfigurationPermission::Write,"renderer.backend","restore-org","restore-tenant",true},
  {"operator",ConfigurationPermission::Apply,"renderer.backend","restore-org","restore-tenant",true},
  {"operator",ConfigurationPermission::Read,"$backup","restore-org","restore-tenant",true},
  {"operator",ConfigurationPermission::Manage,"$backup","restore-org","restore-tenant",true}
 });assert(service.SetPolicyProvider(servicePolicy));
 ConfigurationPrincipal servicePrincipal;servicePrincipal.subject="backup-operator";servicePrincipal.organization="restore-org";servicePrincipal.tenant="restore-tenant";servicePrincipal.roles={"operator"};servicePrincipal.correlation_id="backup-request";
 const auto backendPath=ConfigurationPath::Parse("renderer.backend").Value();
 assert(service.Set(backendPath,"vulkan",servicePrincipal));assert(service.Save());
 assert(service.Set(backendPath,"software",servicePrincipal));assert(service.Save());
 auto serviceHistory=service.ListBackupSnapshots(servicePrincipal);assert(serviceHistory&&serviceHistory.Value().size()==2);
 auto original=std::find_if(serviceHistory.Value().begin(),serviceHistory.Value().end(),[](const auto& item){return item.revision==1;});assert(original!=serviceHistory.Value().end());
 auto serviceRestore=service.PreviewBackupRestore(original->id,servicePrincipal,{"renderer.backend"});assert(serviceRestore);
 assert(service.CommitBackupRestore(serviceRestore.Value().preview_id,servicePrincipal));
 auto serviceRestored=service.GetAuthorized(backendPath,servicePrincipal);assert(serviceRestored&&serviceRestored.Value()==ConfigurationValue("vulkan"));
 assert(service.Save());
 std::error_code ec;std::filesystem::remove_all(directory,ec);return 0;
}
