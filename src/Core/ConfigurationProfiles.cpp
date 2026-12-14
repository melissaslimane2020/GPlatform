#include "GPlatform/Core/ConfigurationProfiles.hpp"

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
        auto temporary = path;
        temporary += ".migration.tmp";
        if (std::filesystem::exists(temporary))
            return fail("migration.temp_exists", "A previous migration temporary file exists; manual recovery is required.");

        {
            std::ofstream output(temporary, std::ios::trunc);
            if (!output) return fail("migration.temp_create_failed", "Migration temporary file could not be created.");
            for (const auto& [key, value] : migrated) output << key << " = " << value << '\n';
            output.flush();
            if (!output) {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                return fail("migration.temp_write_failed", "Migration temporary file could not be written completely.");
            }
        }

        std::error_code error;
        std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return fail("migration.backup_failed", "A verified backup could not be created; original configuration was not changed.");
        }
        report.backupPath = backup;

        std::filesystem::remove(path, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return fail("migration.replace_failed", "Original configuration could not be replaced; backup was retained.");
        }
        std::filesystem::rename(temporary, path, error);
        if (error) {
            std::error_code restoreError;
            std::filesystem::copy_file(backup, path, std::filesystem::copy_options::none, restoreError);
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return fail(restoreError ? "migration.rollback_failed" : "migration.replace_failed",
                restoreError ? "Migration replacement failed and automatic restoration failed; the backup must be restored manually."
                             : "Migration replacement failed; original configuration was restored from backup.");
        }
        return true;
    }
}
