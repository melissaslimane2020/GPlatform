#include "GPlatform/Configuration/ConfigurationBackupRepository.hpp"
#include "GPlatform/Configuration/ConfigurationAuthenticator.hpp"
#include "GPlatform/Configuration/PlatformPaths.hpp"
#include "GPlatform/Configuration/ConfigurationSecretValue.hpp"
#include "GPlatform/Configuration/ConfigurationPath.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <limits>
#include <cctype>
#include <set>

namespace GPlatform::Configuration {
namespace {
std::atomic<std::uint64_t> sequence{1};
std::uint64_t NowMs(){return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::system_clock::now().time_since_epoch()).count());}
bool IsBackupName(const std::string& name){
    if(name.rfind("snapshot-",0)!=0||name.size()<=13||name.substr(name.size()-4)!=".gpc")return false;
    const auto core=name.substr(9,name.size()-13);
    std::size_t fields=0,start=0;
    while(start<=core.size()){
        const auto end=core.find('-',start);
        const auto field=core.substr(start,end==std::string::npos?std::string::npos:end-start);
        if(field.empty()||!std::all_of(field.begin(),field.end(),[](unsigned char c){return c>='0'&&c<='9';}))return false;
        ++fields;if(end==std::string::npos)break;start=end+1;
    }
    return fields==3;
}
void WipeSnapshotSecrets(ConfigurationSnapshot& snapshot) noexcept {
    for (auto& [key, value] : snapshot.values) {
        (void)key;
        ConfigurationSecretValue::SecureErase(value);
    }
    snapshot.values.clear();
    snapshot.secret_keys.clear();
}
}
bool ConfigurationBackupRepository::SupportsAuthenticatedIntegrity() const noexcept {
    return authenticator_&&authenticator_->IsInitialized();
}
ConfigurationBackupRepository::ConfigurationBackupRepository(std::string directory,std::size_t retention,
    std::shared_ptr<ConfigurationSecretProtector> protector,std::shared_ptr<ConfigurationAuthenticator> authenticator)
    :directory_(std::move(directory)),retention_count_(std::max<std::size_t>(1,retention)),
     secret_protector_(std::move(protector)),authenticator_(std::move(authenticator)){}
ConfigurationBackupRepository::~ConfigurationBackupRepository() {
    std::lock_guard lock(mutex_);
    for(auto& [id,pending]:pending_) {
        (void)id;
        WipeSnapshotSecrets(pending.target);
    }
    pending_.clear();
}
std::string ConfigurationBackupRepository::PathFor(const std::string& id) const {
    return (std::filesystem::path(directory_)/id).string();
}
ConfigurationResult<ConfigurationBackupRepository::BackupInfo> ConfigurationBackupRepository::CreateSnapshot(
    const ConfigurationSnapshot& snapshot) {
    auto prepared=Platform::PreparePrivateDirectory(directory_);if(!prepared)return prepared.Error();
    const auto created=NowMs();const auto id="snapshot-"+std::to_string(snapshot.revision)+"-"+std::to_string(created)+"-"+std::to_string(sequence.fetch_add(1))+".gpc";
    auto store=CreateFileConfigurationStore(PathFor(id),{},secret_protector_,authenticator_);
    if(!store)return ConfigurationResult<BackupInfo>::Failure(ConfigurationErrorCode::Unsupported,"Backup snapshot store is unavailable");
    auto saved=store->Save(snapshot);if(!saved)return saved.Error();
    auto retained=ApplyRetention();if(!retained)return retained.Error();
    return BackupInfo{id,snapshot.revision,created};
}
ConfigurationResult<std::vector<ConfigurationBackupRepository::BackupInfo>> ConfigurationBackupRepository::ListSnapshots() const {
    auto prepared=Platform::PreparePrivateDirectory(directory_);if(!prepared)return prepared.Error();
    std::vector<BackupInfo> result;std::error_code ec;
    std::filesystem::directory_iterator iterator(directory_,ec),end;
    if(ec)return ConfigurationResult<std::vector<BackupInfo>>::Failure(ConfigurationErrorCode::Io,"Cannot enumerate backup repository");
    for(;iterator!=end;iterator.increment(ec)){
        if(ec)return ConfigurationResult<std::vector<BackupInfo>>::Failure(ConfigurationErrorCode::Io,"Backup repository enumeration failed");
        const auto& entry=*iterator;
        if(!entry.is_regular_file(ec)){if(ec)return ConfigurationResult<std::vector<BackupInfo>>::Failure(ConfigurationErrorCode::Io,"Cannot inspect backup repository entry");continue;}
        const auto name=entry.path().filename().string();if(!IsBackupName(name))continue;
        auto store=CreateFileConfigurationStore(entry.path().string(),{},secret_protector_,authenticator_);
        auto loaded=store->Load();if(!loaded)return loaded.Error();
        const auto first=name.find('-',9),second=first==std::string::npos?first:name.find('-',first+1);
        std::uint64_t created{};if(second!=std::string::npos){try{created=std::stoull(name.substr(first+1,second-first-1));}catch(...){created=0;}}
        const auto revision=loaded.Value().revision;
        WipeSnapshotSecrets(loaded.Value());
        result.push_back({name,revision,created});
    }
    if(ec)return ConfigurationResult<std::vector<BackupInfo>>::Failure(ConfigurationErrorCode::Io,"Backup repository enumeration failed");
    std::sort(result.begin(),result.end(),[](const auto&a,const auto&b){if(a.revision!=b.revision)return a.revision>b.revision;return a.created_unix_ms>b.created_unix_ms;});
    return result;
}
ConfigurationResult<ConfigurationBackupRepository::RestorePreview> ConfigurationBackupRepository::PreviewRestore(
    const std::string& backupId,const ConfigurationSnapshot& current,const std::vector<std::string>& selectedKeys) {
    if(!IsBackupName(backupId))return ConfigurationResult<RestorePreview>::Failure(ConfigurationErrorCode::InvalidArgument,"Invalid backup identifier");
    auto store=CreateFileConfigurationStore(PathFor(backupId),{},secret_protector_,authenticator_);
    auto loaded=store->Load();if(!loaded)return loaded.Error();
    std::set<std::string,std::less<>> selected(selectedKeys.begin(),selectedKeys.end());
    if(!selectedKeys.empty())for(const auto& key:selectedKeys) {
        if(key.empty()||!ConfigurationPath::Parse(key))
            return ConfigurationResult<RestorePreview>::Failure(ConfigurationErrorCode::InvalidArgument,"Selective restore contains an invalid configuration key",key);
    }
    RestorePreview preview;preview.backup_id=backupId;preview.base_revision=current.revision;
    std::set<std::string,std::less<>> keys;
    if(selectedKeys.empty()){
        for(const auto& item:current.values)keys.insert(item.first);
        for(const auto& item:loaded.Value().values)keys.insert(item.first);
    }else keys=selected;
    for(const auto& key:keys){
        auto before=current.values.find(key);
        auto after=loaded.Value().values.find(key);
        const bool hasBefore=before!=current.values.end(),hasAfter=after!=loaded.Value().values.end();
        if(hasBefore&&hasAfter&&before->second==after->second)continue;
        const bool sensitive=std::find(current.secret_keys.begin(),current.secret_keys.end(),key)!=current.secret_keys.end()||
            std::find(loaded.Value().secret_keys.begin(),loaded.Value().secret_keys.end(),key)!=loaded.Value().secret_keys.end();
        preview.changes.push_back({key,hasBefore,hasAfter,
            sensitive?ConfigurationValue("[REDACTED]"):(hasBefore?before->second:ConfigurationValue{}),
            sensitive?ConfigurationValue("[REDACTED]"):(hasAfter?after->second:ConfigurationValue{}),sensitive});
    }
    std::lock_guard lock(mutex_);
    if(next_preview_id_==std::numeric_limits<std::uint64_t>::max())return ConfigurationResult<RestorePreview>::Failure(
        ConfigurationErrorCode::InvalidArgument,"Restore preview identifier overflow");
    preview.preview_id="restore-"+std::to_string(next_preview_id_++);
    while(pending_.size()>=128) {
        for(auto& item:pending_.begin()->second.target.values)ConfigurationSecretValue::SecureErase(item.second);
        pending_.erase(pending_.begin());
    }
    pending_.insert_or_assign(preview.preview_id,PendingRestore{preview,std::move(loaded.Value()),selectedKeys});
    return preview;
}
ConfigurationResult<ConfigurationSnapshot> ConfigurationBackupRepository::CommitRestore(
    const std::string& previewId,const ConfigurationSnapshot& current) {
    std::lock_guard lock(mutex_);const auto found=pending_.find(previewId);
    if(found==pending_.end())return ConfigurationResult<ConfigurationSnapshot>::Failure(
        ConfigurationErrorCode::NotFound,"Restore preview is unknown or already consumed",previewId);
    if(found->second.preview.base_revision!=current.revision) {
        for(auto& item:found->second.target.values)ConfigurationSecretValue::SecureErase(item.second);
        pending_.erase(found);
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Conflict,"Configuration revision changed after restore preview",previewId);
    }
    if(current.revision==std::numeric_limits<std::uint64_t>::max()) {
        for(auto& item:found->second.target.values)ConfigurationSecretValue::SecureErase(item.second);
        pending_.erase(found);
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::InvalidArgument,"Configuration revision overflow during restore");
    }
    ConfigurationSnapshot restored=current;
    const auto& target=found->second.target;
    const auto& selected=found->second.selected_keys;
    if(selected.empty())restored=target;
    else for(const auto& key:selected){
        const auto value=target.values.find(key);
        if(value==target.values.end()){restored.values.erase(key);restored.value_sources.erase(key);}
        else {restored.values.insert_or_assign(key,value->second);
            const auto source=target.value_sources.find(key);
            if(source==target.value_sources.end())restored.value_sources.erase(key);
            else restored.value_sources.insert_or_assign(key,source->second);}
        const bool targetSecret=std::find(target.secret_keys.begin(),target.secret_keys.end(),key)!=target.secret_keys.end();
        const auto existingSecret=std::find(restored.secret_keys.begin(),restored.secret_keys.end(),key);
        if(targetSecret&&existingSecret==restored.secret_keys.end())restored.secret_keys.push_back(key);
        else if(!targetSecret&&existingSecret!=restored.secret_keys.end())restored.secret_keys.erase(existingSecret);
    }
    restored.revision=current.revision+1;
    for(auto& item:found->second.target.values)ConfigurationSecretValue::SecureErase(item.second);
    found->second.target.values.clear();
    pending_.erase(found);
    return restored;
}
ConfigurationResult<void> ConfigurationBackupRepository::ApplyRetention() {
    auto listed=ListSnapshots();if(!listed)return listed.Error();
    if(listed.Value().size()<=retention_count_)return {};
    for(std::size_t i=retention_count_;i<listed.Value().size();++i){
        const auto path=PathFor(listed.Value()[i].id);std::error_code ec;
        std::filesystem::remove(path,ec);if(ec)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Io,"Cannot remove expired backup snapshot",path);
        std::filesystem::remove(path+".bak",ec);std::filesystem::remove(path+".lock",ec);
    }
    return {};
}
} // namespace GPlatform::Configuration
