#include "GPlatform/Core/ConfigurationProfiles.hpp"
#include "GPlatform/Core/ConfigurationSecurity.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace GPlatform::Core
{
    namespace
    {
        std::string Normalize(std::string_view value)
        {
            std::string result(value);
            std::transform(result.begin(), result.end(), result.begin(),
                [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return result;
        }

        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        void AddMigrationIssue(std::vector<ConfigurationValidationIssue>& issues,
            const std::filesystem::path& path, std::string code, std::string message)
        {
            issues.push_back({path.string(), std::move(message), {}, std::move(code)});
        }

        bool FlushFileToDisk(const std::filesystem::path& path)
        {
            HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) return false;
            const bool flushed = FlushFileBuffers(file) != FALSE;
            CloseHandle(file);
            return flushed;
        }

        std::shared_ptr<const ConfigurationSchema> ProfileSchema()
        {
            static const auto schema = []
            {
                auto result = std::make_shared<ConfigurationSchema>();
                const auto registerSetting = [&](ConfigurationSettingDefinition definition)
                { return result->Register(std::move(definition)); };

                ConfigurationSettingDefinition profile;
                profile.key = "runtime.profile";
                profile.type = ConfigurationValueType::Enumeration;
                profile.defaultValue = "Editor";
                profile.allowedValues = {"Development", "Production", "Editor", "Player"};
                if (!registerSetting(std::move(profile))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition vsync;
                vsync.key = "renderer.vsync";
                vsync.type = ConfigurationValueType::Boolean;
                vsync.defaultValue = "true";
                if (!registerSetting(std::move(vsync))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition autoSave;
                autoSave.key = "editor.auto_save";
                autoSave.type = ConfigurationValueType::Boolean;
                autoSave.defaultValue = "false";
                if (!registerSetting(std::move(autoSave))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition interval;
                interval.key = "editor.auto_save_interval_seconds";
                interval.type = ConfigurationValueType::Integer;
                interval.defaultValue = "120";
                interval.minimum = 5;
                interval.maximum = 3600;
                if (!registerSetting(std::move(interval))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition workers;
                workers.key = "jobs.worker_count";
                workers.type = ConfigurationValueType::Integer;
                workers.defaultValue = "0";
                workers.minimum = 0;
                workers.maximum = 256;
                if (!registerSetting(std::move(workers))) return std::shared_ptr<const ConfigurationSchema>{};

                ConfigurationSettingDefinition arena;
                arena.key = "memory.frame_arena_bytes";
                arena.type = ConfigurationValueType::Integer;
                arena.defaultValue = "1048576";
                arena.minimum = 65536;
                arena.maximum = 67108864;
                if (!registerSetting(std::move(arena))) return std::shared_ptr<const ConfigurationSchema>{};
                return std::shared_ptr<const ConfigurationSchema>(std::move(result));
            }();
            return schema;
        }
    }

    bool ConfigurationProfileManager::Parse(std::string_view name, ConfigurationProfile& profile)
    {
        const auto normalized = Normalize(name);
        if (normalized == "development") profile = ConfigurationProfile::Development;
        else if (normalized == "production") profile = ConfigurationProfile::Production;
        else if (normalized == "editor") profile = ConfigurationProfile::Editor;
        else if (normalized == "player") profile = ConfigurationProfile::Player;
        else return false;
        return true;
    }

    const char* ConfigurationProfileManager::Name(ConfigurationProfile profile) noexcept
    {
        switch (profile)
        {
        case ConfigurationProfile::Development: return "Development";
        case ConfigurationProfile::Production: return "Production";
        case ConfigurationProfile::Editor: return "Editor";
        case ConfigurationProfile::Player: return "Player";
        }
        return "Editor";
    }

    ConfigurationProfile ConfigurationProfileManager::Resolve(std::string_view requested,
        ConfigurationProfile fallback)
    {
        ConfigurationProfile profile{};
        return Parse(requested, profile) ? profile : fallback;
    }

    bool ConfigurationProfileManager::Load(ConfigurationProfile profile,
        const std::filesystem::path& profilesDirectory, Configuration& configuration,
        std::vector<ConfigurationValidationIssue>* issues)
    {
        Configuration candidate = configuration;
        const auto schema = ProfileSchema();
        if (!schema || !candidate.AttachSchema(schema, true, issues)) return false;

        std::unordered_map<std::string, std::string> defaults;
        for (const auto& [key, definition] : schema->Definitions())
            defaults.emplace(key, definition.defaultValue);
        if (!candidate.SetMany(defaults, issues)) return false;

        const auto path = profilesDirectory / (std::string(Name(profile)) + ".cfg");
        if (!candidate.Load(path, issues)) return false;
        if (candidate.Get("runtime.profile") != Name(profile))
        {
            if (issues) issues->push_back({"runtime.profile",
                "Profile file identity does not match the requested profile.",
                candidate.Get("runtime.profile"), "profile.identity_mismatch"});
            return false;
        }
        configuration = std::move(candidate);
        return true;
    }

    ConfigurationMigrationManager::ConfigurationMigrationManager()
    {
        (void)Register(1, [](Values& values, ConfigurationMigrationReport& report,
            std::vector<ConfigurationValidationIssue>&) {
            const auto rename = [&](const char* oldKey, const char* newKey) {
                const auto oldValue = values.find(oldKey);
                if (oldValue == values.end()) return;
                // If both names exist, retain both values rather than discard either.
                if (!values.contains(newKey)) {
                    values.emplace(newKey, oldValue->second);
                    values.erase(oldValue);
                    report.changedKeys.emplace_back(std::string(oldKey) + " -> " + newKey);
                }
            };
            rename("renderer.vsync_enabled", "renderer.vsync");
            rename("editor.autosave", "editor.auto_save");
            rename("editor.autosave_interval", "editor.auto_save_interval_seconds");
            rename("jobs.thread_count", "jobs.worker_count");
            values.insert_or_assign("configuration.version", "2");
            report.changedKeys.emplace_back("configuration.version");
            report.appliedMigrations.emplace_back("1 -> 2");
            return true;
        });
    }

    bool ConfigurationMigrationManager::Register(int fromVersion, MigrationStep migration,
        std::string* error)
    {
        if (fromVersion < 1 || !migration || m_migrations.contains(fromVersion)) {
            if (error) *error = "Migration version must be positive and unique, and its callback must be valid.";
            return false;
        }
        m_migrations.emplace(fromVersion, std::move(migration));
        if (error) error->clear();
        return true;
    }

    bool ConfigurationMigrationManager::Migrate(const std::filesystem::path& path, int targetVersion,
        ConfigurationMigrationReport& report,
        std::vector<ConfigurationValidationIssue>* issues,
        std::shared_ptr<const ConfigurationSchema> schema) const
    {
        report = {};
        if (issues) issues->clear();
        const auto fail = [&](const std::string& code, const std::string& message) {
            if (issues) AddMigrationIssue(*issues, path, code, message);
            return false;
        };
        if (targetVersion < 1)
            return fail("migration.target_invalid", "Target configuration version must be positive.");

        std::ifstream input(path);
        if (!input) return fail("migration.open_failed", "Configuration file could not be opened for migration.");
        Values values;
        std::string line;
        std::size_t lineNumber = 0;
        while (std::getline(input, line)) {
            ++lineNumber;
            const auto trimmed = Trim(line);
            if (trimmed.empty() || trimmed.front() == '#' || trimmed.front() == ';') continue;
            const auto separator = trimmed.find('=');
            if (separator == std::string::npos)
                return fail("migration.parse_error", "Malformed configuration line " + std::to_string(lineNumber) + ".");
            auto key = Trim(trimmed.substr(0, separator));
            auto value = Trim(trimmed.substr(separator + 1));
            if (key.empty()) return fail("migration.empty_key", "Configuration contains an empty key.");
            values.insert_or_assign(std::move(key), std::move(value));
        }
        if (input.bad()) return fail("migration.read_failed", "Configuration file could not be read completely.");

        int sourceVersion = 1;
        const auto version = values.find("configuration.version");
        if (version != values.end()) {
            try {
                std::size_t consumed = 0;
                sourceVersion = std::stoi(version->second, &consumed);
                if (consumed != version->second.size() || sourceVersion < 1)
                    return fail("migration.version_invalid", "Configuration version marker is invalid.");
            } catch (...) {
                return fail("migration.version_invalid", "Configuration version marker is invalid.");
            }
        }
        report.sourceVersion = sourceVersion;
        report.targetVersion = targetVersion;
        if (sourceVersion > targetVersion)
            return fail("migration.newer_version", "Configuration was created by a newer engine version.");
        if (sourceVersion == targetVersion) return true;

        Values migrated = values;
        int current = sourceVersion;
        while (current < targetVersion) {
            const auto step = m_migrations.find(current);
            if (step == m_migrations.end())
                return fail("migration.path_missing", "No registered migration exists from version " + std::to_string(current) + ".");
            std::vector<ConfigurationValidationIssue> stepIssues;
            if (!step->second(migrated, report, stepIssues)) {
                if (issues) *issues = std::move(stepIssues);
                return fail("migration.step_failed", "Migration step from version " + std::to_string(current) + " failed.");
            }
            ++current;
            migrated.insert_or_assign("configuration.version", std::to_string(current));
            if (schema) {
                std::unordered_map<std::string, std::string> validationValues(
                    migrated.begin(), migrated.end());
                std::vector<ConfigurationValidationIssue> validationIssues;
                if (!schema->Validate(validationValues, validationIssues)) {
                    if (issues) *issues = std::move(validationIssues);
                    return fail("migration.validation_failed",
                        "Migrated configuration does not satisfy the current schema.");
                }
            }
        }

        std::filesystem::path backup = path;
        backup += ".pre-migration-v" + std::to_string(sourceVersion) + ".bak";
        for (unsigned int suffix = 1; std::filesystem::exists(backup); ++suffix) {
            backup = path;
            backup += ".pre-migration-v" + std::to_string(sourceVersion) + "-" + std::to_string(suffix) + ".bak";
        }
        // Build and validate the complete migrated snapshot before touching disk.
        std::unordered_map<std::string, std::string> migratedValues(
            migrated.begin(), migrated.end());
        Configuration migratedConfiguration;
        if (!migratedConfiguration.SetMany(migratedValues, issues))
            return fail("migration.snapshot_invalid",
                "Migrated settings could not be assembled into a configuration snapshot.");
        if (schema && !migratedConfiguration.AttachSchema(schema, false, issues))
            return fail("migration.validation_failed",
                "Migrated configuration does not satisfy the current schema.");

        // Keep the named migration archive as well as the rolling atomic backup
        // created by Configuration::Save. The original remains untouched if
        // either backup creation or the atomic replacement fails.
        std::vector<std::pair<std::string, std::string>> backupEntries(values.begin(), values.end());
        std::sort(backupEntries.begin(), backupEntries.end(),
            [](const auto& left, const auto& right) { return left.first < right.first; });
        bool backupReady = true;
        {
            std::ofstream output(backup, std::ios::binary | std::ios::out | std::ios::trunc);
            if (!output) backupReady = false;
            for (const auto& [key, storedValue] : backupEntries)
            {
                if (!backupReady) break;
                std::string value = storedValue;
                if (ConfigurationSecurity::IsSensitiveKey(key) && !value.starts_with("dpapi:v1:"))
                {
                    std::string protectedValue;
                    if (!ConfigurationSecurity::ProtectSecret(value, protectedValue))
                    {
                        backupReady = false;
                        break;
                    }
                    value = std::move(protectedValue);
                }
                output << key << " = " << value << "\n";
                if (!output) backupReady = false;
            }
            output.flush();
            if (!output) backupReady = false;
        }
        std::error_code error;
        if (!backupReady || !FlushFileToDisk(backup) ||
            !ConfigurationSecurity::ApplyPrivateFilePermissions(backup))
        {
            std::error_code ignored;
            std::filesystem::remove(backup, ignored);
            return fail("migration.backup_failed",
                "A durable, encrypted and access-restricted pre-migration backup could not be created; original configuration was not changed.");
        }
        report.backupPath = backup;

        if (!migratedConfiguration.Save(path, issues))
            return fail("migration.persist_failed",
                "Atomic persistence of the migrated configuration failed; the original file and migration backup were retained.");
        return true;
    }
}
