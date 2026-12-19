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
