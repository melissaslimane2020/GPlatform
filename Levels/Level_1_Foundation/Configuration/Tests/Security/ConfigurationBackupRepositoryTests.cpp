#include "GPlatform/Configuration/ConfigurationBackupRepository.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <string>
#include <filesystem>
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
 const auto directory=std::filesystem::temp_directory_path()/"gplatform-versioned-backups";
 assert(Platform::PreparePrivateDirectory(directory));
 ConfigurationBackupRepository backups(directory.string(),2,std::make_shared<TestProtector>());
 ConfigurationSnapshot first;first.revision=1;first.values={{"renderer.mode","safe"},{"jobs.workers",1},{"service.token","initial-secret"}};first.secret_keys={"service.token"};
 auto b1=backups.CreateSnapshot(first);assert(b1);
 ConfigurationSnapshot second=first;second.revision=2;second.values["renderer.mode"]="fast";second.values["service.token"]="intermediate-secret";
 auto b2=backups.CreateSnapshot(second);assert(b2);
 ConfigurationSnapshot third=second;third.revision=3;third.values["jobs.workers"]=8;third.values["service.token"]="latest-secret";
 auto b3=backups.CreateSnapshot(third);assert(b3);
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
 assert(service.Set(ConfigurationPath::Parse("renderer.backend").Value(),"vulkan"));assert(service.Save());
 assert(service.Set(ConfigurationPath::Parse("renderer.backend").Value(),"software"));assert(service.Save());
 auto serviceHistory=serviceBackups->ListSnapshots();assert(serviceHistory&&serviceHistory.Value().size()==2);
 auto serviceRestore=serviceBackups->PreviewRestore(serviceHistory.Value()[1].id,service.Snapshot(),{"renderer.backend"});assert(serviceRestore);
 auto serviceCandidate=serviceBackups->CommitRestore(serviceRestore.Value().preview_id,service.Snapshot());assert(serviceCandidate);
 assert(serviceCandidate.Value().values.at("renderer.backend")==ConfigurationValue("vulkan"));
 std::error_code ec;std::filesystem::remove_all(directory,ec);return 0;
}
