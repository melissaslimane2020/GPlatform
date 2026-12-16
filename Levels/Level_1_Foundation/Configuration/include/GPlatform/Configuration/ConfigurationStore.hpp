#pragma once
#include "ConfigurationResult.hpp"
#include "ConfigurationSnapshot.hpp"
#include <memory>
#include <string>
namespace GPlatform::Configuration {
class ConfigurationStore { public: virtual ~ConfigurationStore()=default; virtual ConfigurationResult<ConfigurationSnapshot> Load()=0; virtual ConfigurationResult<void> Save(const ConfigurationSnapshot&)=0; };
std::shared_ptr<ConfigurationStore> CreateFileConfigurationStore(std::string path);
std::shared_ptr<ConfigurationStore> CreateMemoryConfigurationStore();
}
