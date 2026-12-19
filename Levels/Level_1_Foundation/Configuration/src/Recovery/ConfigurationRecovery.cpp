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

ConfigurationResult<ConfigurationRecoveryReport> ConfigurationRecovery::RecoverAndRepair(
    const std::string& primary, const std::string& backup) const {
    auto report = RecoverDetailed(primary, backup);
    if (!report) return report.Error();
    if (report.Value().selected_candidate == "backup") {
        auto store = CreateFileConfigurationStore(primary);
        auto repaired = store->Save(report.Value().snapshot);
        if (!repaired) return repaired.Error();
        report.Value().selection_reason += "; primary_repaired_from_backup";
    }
    return report;
}

ConfigurationResult<ConfigurationSnapshot> ConfigurationRecovery::Recover(
    const std::string& primary, const std::string& backup) const {
    auto report = RecoverDetailed(primary, backup);
    if (!report) return report.Error();
    return std::move(report.Value().snapshot);
}

}
