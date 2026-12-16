#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include <mutex>
namespace GPlatform::Configuration {
namespace {class MemoryStore final:public ConfigurationStore {std::mutex mutex_;ConfigurationSnapshot snapshot_;
public:ConfigurationResult<ConfigurationSnapshot> Load()override{std::lock_guard l(mutex_);return snapshot_;}
ConfigurationResult<void> Save(const ConfigurationSnapshot& s)override{std::lock_guard l(mutex_);if(s.revision<snapshot_.revision)return ConfigurationResult<void>::Failure(ConfigurationErrorCode::Conflict,"Refusing stale snapshot");snapshot_=s;return{};}};}
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore(){return std::make_shared<MemoryStore>();}
}
