#include "GPlatform/Configuration/ConfigurationRecovery.hpp"

namespace GPlatform::Configuration {

ConfigurationResult<ConfigurationRecoveryReport> ConfigurationRecovery::RecoverDetailed(
    const std::string& primary, const std::string& backup) const {
    if (backup != primary + ".bak")
        return ConfigurationResult<ConfigurationRecoveryReport>::Failure(
            ConfigurationErrorCode::InvalidArgument,
            "Recovery backup must be the primary file's adjacent .bak candidate");
    auto store = CreateFileConfigurationStore(primary);
    if (!store)
        return ConfigurationResult<ConfigurationRecoveryReport>::Failure(
            ConfigurationErrorCode::Unsupported, "File configuration recovery engine is unavailable");
    return store->LoadWithReport();
}

ConfigurationResult<ConfigurationSnapshot> ConfigurationRecovery::Recover(
    const std::string& primary, const std::string& backup) const {
    auto report = RecoverDetailed(primary, backup);
    if (!report) return report.Error();
    return std::move(report.Value().snapshot);
}

}
