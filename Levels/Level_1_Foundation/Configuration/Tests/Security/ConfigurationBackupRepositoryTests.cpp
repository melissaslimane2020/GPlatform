#include "GPlatform/Configuration/ConfigurationBackupRepository.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include <cassert>
#include <filesystem>
using namespace GPlatform::Configuration;
int main(){
 const auto directory=std::filesystem::temp_directory_path()/"gplatform-versioned-backups";
 assert(Platform::PreparePrivateDirectory(directory));
 ConfigurationBackupRepository backups(directory.string(),2);
 ConfigurationSnapshot first;first.revision=1;first.values={{"renderer.mode","safe"},{"jobs.workers",1}};
 auto b1=backups.CreateSnapshot(first);assert(b1);
 ConfigurationSnapshot second=first;second.revision=2;second.values["renderer.mode"]="fast";
 auto b2=backups.CreateSnapshot(second);assert(b2);
 ConfigurationSnapshot third=second;third.revision=3;third.values["jobs.workers"]=8;
 auto b3=backups.CreateSnapshot(third);assert(b3);
 auto listed=backups.ListSnapshots();assert(listed&&listed.Value().size()==2);assert(listed.Value()[0].revision==3);assert(listed.Value()[1].revision==2);
 ConfigurationSnapshot current;current.revision=4;current.values={{"renderer.mode","custom"},{"jobs.workers",99},{"editor.theme","dark"}};
 auto preview=backups.PreviewRestore(b2.Value().id,current,{"renderer.mode"});assert(preview);assert(preview.Value().changes.size()==1);
 auto restored=backups.CommitRestore(preview.Value().preview_id,current);assert(restored);assert(restored.Value().revision==5);
 assert(restored.Value().values.at("renderer.mode")==ConfigurationValue("fast"));
 assert(restored.Value().values.at("jobs.workers")==ConfigurationValue(99));
 assert(restored.Value().values.at("editor.theme")==ConfigurationValue("dark"));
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
