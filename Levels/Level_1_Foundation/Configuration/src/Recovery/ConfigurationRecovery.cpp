#include "GPlatform/Configuration/ConfigurationRecovery.hpp"
#include "GPlatform/Configuration/ConfigurationStore.hpp"

namespace GPlatform::Configuration {

ConfigurationResult<ConfigurationSnapshot> ConfigurationRecovery::Recover(
    const std::string& primary, const std::string& backup) const {
    // FileConfigurationStore owns the single hardened candidate reader and
    // recovery policy. Its adjacent backup is the supplied backup path.
    if (backup != primary + ".bak") {
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::InvalidArgument,
            "Recovery backup must be the primary file's adjacent .bak candidate");
    }
    auto store = CreateFileConfigurationStore(primary);
    if (!store)
        return ConfigurationResult<ConfigurationSnapshot>::Failure(
            ConfigurationErrorCode::Unsupported, "File configuration recovery engine is unavailable");
    return store->Load();
}

}
