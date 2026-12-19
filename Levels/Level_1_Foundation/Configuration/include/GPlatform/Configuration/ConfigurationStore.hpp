#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <functional>
#include <memory>
#include <string>

namespace GPlatform::Configuration {

class ConfigurationSecretProtector;

enum class ConfigurationSaveStage {
    TemporaryCreated,
    TemporaryWritten,
    TemporaryFlushed,
    BackupCopied,
    BackupFlushed,
    BackupPublished,
    BackupDirectoryFlushed,
    PrimaryReplaced,
    PrimaryDirectoryFlushed
};

using ConfigurationSaveFaultInjector = std::function<bool(ConfigurationSaveStage)>;

// Trusted persistence boundary used by ConfigurationService. Load() returns
// decrypted in-memory snapshots so the service can validate and publish them;
// never expose a store instance or its Load() result to extensions, plugins, or
// other callers that have not passed ConfigurationService secret authorization.
class ConfigurationStore {
public:
    virtual ~ConfigurationStore() = default;
    virtual ConfigurationResult<ConfigurationSnapshot> Load() = 0;
    virtual ConfigurationResult<void> Save(const ConfigurationSnapshot&) = 0;
};

std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
    std::string path,
    ConfigurationSaveFaultInjector faultInjector = {},
    std::shared_ptr<ConfigurationSecretProtector> secretProtector = {});
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore();

} // namespace GPlatform::Configuration
