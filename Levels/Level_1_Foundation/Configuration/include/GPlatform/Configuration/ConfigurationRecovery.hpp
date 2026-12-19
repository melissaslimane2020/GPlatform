#pragma once
#include "ConfigurationStore.hpp"
#include <string>

namespace GPlatform::Configuration {
class ConfigurationRecovery {
public:
    ConfigurationResult<ConfigurationRecoveryReport> RecoverDetailed(
        const std::string& primary, const std::string& backup) const;
    ConfigurationResult<ConfigurationRecoveryReport> RecoverAndRepair(
        const std::string& primary, const std::string& backup) const;
    ConfigurationResult<ConfigurationSnapshot> Recover(
        const std::string& primary, const std::string& backup) const;
};
}
