#pragma once

#include "GPlatform/Core/Configuration.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Core
{
    enum class ConfigurationProfile
    {
        Development,
        Production,
        Editor,
        Player
    };

    class ConfigurationProfileManager final
    {
    public:
        [[nodiscard]] static bool Parse(std::string_view name, ConfigurationProfile& profile);
        [[nodiscard]] static const char* Name(ConfigurationProfile profile) noexcept;
        [[nodiscard]] static ConfigurationProfile Resolve(std::string_view requested,
            ConfigurationProfile fallback = ConfigurationProfile::Editor);

        // Loads Profiles/<Profile>.cfg transactionally on top of the supplied
        // configuration. Missing or invalid profile files are reported, never ignored.
        [[nodiscard]] static bool Load(ConfigurationProfile profile,
            const std::filesystem::path& profilesDirectory,
            Configuration& configuration,
            std::vector<ConfigurationValidationIssue>* issues = nullptr);
    };

    struct ConfigurationMigrationReport
    {
        int sourceVersion = 0;
        int targetVersion = 0;
        std::filesystem::path backupPath;
        std::vector<std::string> appliedMigrations;
        std::vector<std::string> changedKeys;
    };

    // Versioned, sequential and transactional migration for persisted configuration
    // files. A missing version marker is treated as legacy version 1.
    class ConfigurationMigrationManager final
    {
    public:
        using Values = std::map<std::string, std::string>;
        using MigrationStep = std::function<bool(Values&, ConfigurationMigrationReport&,
            std::vector<ConfigurationValidationIssue>&)>;

        static constexpr int CurrentVersion = 2;
        ConfigurationMigrationManager();

        [[nodiscard]] bool Register(int fromVersion, MigrationStep migration,
            std::string* error = nullptr);
        [[nodiscard]] bool Migrate(const std::filesystem::path& path, int targetVersion,
            ConfigurationMigrationReport& report,
            std::vector<ConfigurationValidationIssue>* issues = nullptr) const;
    private:
        std::map<int, MigrationStep> m_migrations;
    };
}
