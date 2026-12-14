#include "GPlatform/Core/ConfigurationProfiles.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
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
            output << "renderer.vsync = not-a-boolean\\n";
        }
        Require(!ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            root, configuration, &issues), "schema-invalid profile value was accepted");
        Require(configuration.Get("runtime.profile") == beforeFailure,
            "schema-invalid profile partially mutated live configuration");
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
            "identity mismatch partially mutated live configuration");

        std::filesystem::remove_all(root);
        std::cout << "Configuration profile tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Configuration profile tests failed: " << exception.what() << '\n';
        return 1;
    }
}
