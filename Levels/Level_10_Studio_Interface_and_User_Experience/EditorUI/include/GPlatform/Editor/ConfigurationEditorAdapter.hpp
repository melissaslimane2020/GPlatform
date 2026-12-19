#pragma once
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include <string>
#include <filesystem>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <vector>

namespace GPlatform::Editor {

struct ConfigurationEditorEntry {
    std::string path;
    std::string category;
    std::string owner;
    std::string description;
    std::string type;
    GPlatform::Configuration::ConfigurationSensitivity sensitivity{GPlatform::Configuration::ConfigurationSensitivity::Public};
    GPlatform::Configuration::ConfigurationMutability mutability{GPlatform::Configuration::ConfigurationMutability::Mutable};
    GPlatform::Configuration::ConfigurationApplyPolicy apply_policy{GPlatform::Configuration::ConfigurationApplyPolicy::Immediate};
    bool deprecated{false};
};

class ConfigurationEditorAdapter final {
public:
    ConfigurationEditorAdapter(GPlatform::Configuration::ConfigurationService& service,
        GPlatform::Configuration::ConfigurationPrincipal principal)
        :service_(service),principal_(std::move(principal)){}

    GPlatform::Configuration::ConfigurationResult<std::vector<ConfigurationEditorEntry>>
        Search(std::string filter = {}) const;
    GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationValue>
        Read(const GPlatform::Configuration::ConfigurationPath& path) const;
    GPlatform::Configuration::ConfigurationResult<void> Write(
        const GPlatform::Configuration::ConfigurationPath& path,
        GPlatform::Configuration::ConfigurationValue value);
    GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationSecretValue>
        RevealSecret(const GPlatform::Configuration::ConfigurationPath& path) const;
    GPlatform::Configuration::ConfigurationResult<GPlatform::Configuration::ConfigurationProfileStore::ImportPreview>
        PreviewImport(const std::filesystem::path& file,std::string profile_name,
            GPlatform::Configuration::ConfigurationScope scope = GPlatform::Configuration::ConfigurationScope::Global);
    GPlatform::Configuration::ConfigurationResult<void> CommitImport(
        const std::string& preview_id,std::uint64_t expected_revision);
    GPlatform::Configuration::ConfigurationResult<std::vector<GPlatform::Configuration::ConfigurationAuditEvent>>
        Audit(std::uint64_t from_unix_ms = 0,std::uint64_t to_unix_ms = 0,std::size_t limit = 1000) const;

private:
    GPlatform::Configuration::ConfigurationService& service_;
    GPlatform::Configuration::ConfigurationPrincipal principal_;
};

} // namespace GPlatform::Editor
