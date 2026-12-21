#include "GPlatform/Core/ConfigurationProfiles.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }
}

int main()
{
    using namespace GPlatform::Core;
    try
    {
        ConfigurationProfile profile{};
        Require(ConfigurationProfileManager::Parse("development", profile) &&
            profile == ConfigurationProfile::Development, "case-insensitive Development parsing failed");
        Require(ConfigurationProfileManager::Parse("PRODUCTION", profile) &&
            profile == ConfigurationProfile::Production, "Production parsing failed");
        Require(ConfigurationProfileManager::Parse("Editor", profile) &&
            profile == ConfigurationProfile::Editor, "Editor parsing failed");
        Require(ConfigurationProfileManager::Parse("Player", profile) &&
            profile == ConfigurationProfile::Player, "Player parsing failed");
        Require(!ConfigurationProfileManager::Parse("Staging", profile),
            "unknown profile was accepted");
        Require(ConfigurationProfileManager::Resolve("invalid") == ConfigurationProfile::Editor,
            "profile fallback is incorrect");

        const auto root = std::filesystem::temp_directory_path() / "gplatform-configuration-profiles-test";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
        {
            std::ofstream output(root / "Development.cfg");
            output << "runtime.profile = Development\n";
            output << "renderer.vsync = false\n";
            output << "jobs.worker_count = 6\n";
        }
        {
            std::ofstream output(root / "Production.cfg");
            output << "runtime.profile = Production\n";
            output << "renderer.vsync = true\n";
            output << "logging.level = warning\n";
        }

        Configuration configuration;
        Require(configuration.Set("project.custom_flag", "keep"),
            "base configuration setup failed");
        std::vector<ConfigurationValidationIssue> issues;
        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Development,
            root, configuration, &issues), "Development profile failed to load");
        Require(configuration.Get("runtime.profile") == "Development",
            "profile identity was not applied");
        Require(!configuration.GetBool("renderer.vsync", true),
            "profile override was not applied");
        Require(configuration.GetInt("jobs.worker_count", 0) == 6,
            "profile worker setting was not applied");
        Require(configuration.Get("project.custom_flag") == "keep",
            "profile load discarded unrelated base settings");

        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Production,
            root, configuration, &issues), "Production profile failed to load");
        Require(configuration.Get("runtime.profile") == "Production",
            "switching profiles did not replace profile identity");
        Require(configuration.GetBool("renderer.vsync", false),
            "switching profiles did not replace the previous profile value");

        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Development,
            root, configuration, &issues), "Development profile reload failed");
        Require(configuration.GetBool("editor.auto_save", false),
            "Development profile did not enable auto-save");
        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Player,
            root, configuration, &issues), "Player profile failed to load");
        Require(!configuration.GetBool("editor.auto_save", true),
            "Player profile inherited an editor-only setting from Development");
        Require(configuration.Get("project.custom_flag") == "keep",
            "profile switch discarded unrelated configuration");

        const auto beforeFailure = configuration.Get("runtime.profile");
        Require(!ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            root, configuration, &issues), "missing profile file was silently accepted");
        Require(configuration.Get("runtime.profile") == beforeFailure,
            "failed profile load mutated live configuration");
        Require(!issues.empty(), "missing profile did not provide diagnostics");

        {
            std::ofstream output(root / "Editor.cfg");
            output << "valid line\n";
        }
        Require(!ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            root, configuration, &issues), "malformed profile file was accepted");
        Require(configuration.Get("runtime.profile") == beforeFailure,
            "malformed profile partially mutated live configuration");

        {
            std::ofstream output(root / "Editor.cfg");
            output << "runtime.profile = Editor\\n";
            output << "renderer.vsync = not-a-boolean\n";
        }
        Require(!ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            root, configuration, &issues), "schema-invalid profile value was accepted");
        Require(configuration.Get("runtime.profile") == beforeFailure,
            "schema-invalid profile partially mutated configuration");
        bool sawInvalidBoolean = false;
        for (const auto& issue : issues)
            if (issue.key == "renderer.vsync" && issue.code == "value.invalid")
                sawInvalidBoolean = true;
        Require(sawInvalidBoolean, "profile schema validation diagnostics are missing");

        {
            std::ofstream output(root / "Editor.cfg");
            output << "runtime.profile = Production\\n";
        }
        Require(!ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            root, configuration, &issues), "profile identity mismatch was accepted");
        Require(configuration.Get("runtime.profile") == beforeFailure,
            "identity mismatch partially mutated configuration");

        const auto legacy = root / "User.cfg";
        {
            std::ofstream output(legacy);
            output << "# legacy user settings\n";
            output << "renderer.vsync_enabled = false\n";
            output << "editor.autosave = true\n";
            output << "editor.autosave_interval = 45\n";
            output << "jobs.thread_count = 7\n";
            output << "custom.plugin.setting = preserve-me\n";
        }
        ConfigurationMigrationManager migrations;
        ConfigurationMigrationReport report;
        Require(migrations.Migrate(legacy, ConfigurationMigrationManager::CurrentVersion,
            report, &issues), "legacy configuration migration failed");
        Require(report.sourceVersion == 1 && report.targetVersion == 2,
            "migration version report is incorrect");
        Require(report.appliedMigrations.size() == 1 && !report.backupPath.empty(),
            "migration registry or backup report is missing");
        Configuration migrated;
        Require(migrated.Load(legacy, &issues), "migrated configuration could not be loaded");
        Require(migrated.Get("renderer.vsync") == "false", "legacy renderer key was not transformed");
        Require(migrated.Get("editor.auto_save") == "true", "legacy autosave key was not transformed");
        Require(migrated.GetInt("editor.auto_save_interval_seconds", 0) == 45,
            "legacy autosave interval was not transformed");
        Require(migrated.GetInt("jobs.worker_count", 0) == 7, "legacy worker count was not transformed");
        Require(migrated.Get("custom.plugin.setting") == "preserve-me",
            "unknown plugin setting was lost during migration");
        Require(migrated.Get("configuration.version") == "2", "new version marker was not written");
        Require(std::filesystem::exists(report.backupPath), "pre-migration backup does not exist");
        std::ifstream migratedFile(legacy, std::ios::binary);
        std::string atomicHeader;
        std::getline(migratedFile, atomicHeader);
        Require(atomicHeader.rfind("# GPLATFORM_ATOMIC_V1 checksum=", 0) == 0,
            "migration output was not committed through atomic persistence");
        Require(std::filesystem::exists(legacy.string() + ".bak"),
            "migration did not retain the rolling atomic backup");

        ConfigurationMigrationReport repeated;
        Require(migrations.Migrate(legacy, ConfigurationMigrationManager::CurrentVersion,
            repeated, &issues), "idempotent second migration failed");
        Require(repeated.appliedMigrations.empty() && repeated.backupPath.empty(),
            "already-current configuration was migrated or backed up again");

        const auto future = root / "Future.cfg";
        { std::ofstream output(future); output << "configuration.version = 99\n"; }
        Require(!migrations.Migrate(future, ConfigurationMigrationManager::CurrentVersion,
            repeated, &issues), "future configuration version was accepted");
        Require(!issues.empty() && issues.front().code == "migration.newer_version",
            "future version rejection did not provide a diagnostic");

        const auto invalid = root / "Invalid.cfg";
        { std::ofstream output(invalid); output << "broken-line-without-equals\n"; }
        Require(!migrations.Migrate(invalid, ConfigurationMigrationManager::CurrentVersion,
            repeated, &issues), "malformed legacy configuration was migrated");
        Require(!std::filesystem::exists(invalid.string() + ".pre-migration-v1.bak"),
            "backup was created for a file that failed parsing");

        const auto schemaRejected = root / "SchemaRejected.cfg";
        { std::ofstream output(schemaRejected); output << "renderer.vsync_enabled = not-a-boolean\\n"; }
        auto currentSchema = std::make_shared<ConfigurationSchema>();
        ConfigurationSettingDefinition vsyncSetting;
        vsyncSetting.key = "renderer.vsync";
        vsyncSetting.type = ConfigurationValueType::Boolean;
        vsyncSetting.defaultValue = "true";
        Require(currentSchema->Register(vsyncSetting), "migration validation schema setup failed");
        Require(!migrations.Migrate(schemaRejected, ConfigurationMigrationManager::CurrentVersion,
            repeated, &issues, currentSchema), "schema-invalid migrated value was accepted");
        Require(!issues.empty() && issues.back().code == "migration.validation_failed",
            "schema-invalid migration did not report a validation failure");
        std::ifstream rejectedInput(schemaRejected);
        const std::string rejectedText((std::istreambuf_iterator<char>(rejectedInput)),
            std::istreambuf_iterator<char>());
        Require(rejectedText.find("renderer.vsync_enabled = not-a-boolean") != std::string::npos &&
            rejectedText.find("configuration.version") == std::string::npos,
            "schema-invalid migration changed the original file");
        Require(!std::filesystem::exists(schemaRejected.string() + ".pre-migration-v1.bak"),
            "schema-invalid migration created a backup despite being rejected");

        std::filesystem::remove_all(root);
        std::cout << "Configuration profile and migration tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Configuration profile and migration tests failed: " << exception.what() << '\n';
        return 1;
    }
}
