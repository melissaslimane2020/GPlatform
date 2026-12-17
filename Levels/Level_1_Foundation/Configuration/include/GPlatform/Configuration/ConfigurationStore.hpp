#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <functional>
#include <memory>
#include <string>

namespace GPlatform::Configuration {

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

// Returning true aborts the save at the named durable boundary. Tests may terminate
// the process from this callback to exercise restart recovery without production hooks.
using ConfigurationSaveFaultInjector = std::function<bool(ConfigurationSaveStage)>;

class ConfigurationStore {
public:
    virtual ~ConfigurationStore() = default;
    virtual ConfigurationResult<ConfigurationSnapshot> Load() = 0;
    virtual ConfigurationResult<void> Save(const ConfigurationSnapshot&) = 0;
};

std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(
    std::string path, ConfigurationSaveFaultInjector faultInjector = {});
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore();

} // namespace GPlatform::Configuration
