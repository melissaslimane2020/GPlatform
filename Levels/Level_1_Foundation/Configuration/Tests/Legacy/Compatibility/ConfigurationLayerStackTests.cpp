#include "GPlatform/Core/ConfigurationLayerStack.hpp"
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
        const auto root = std::filesystem::temp_directory_path() / "gplatform-configuration-layers-test";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);

        Configuration base;
        std::vector<ConfigurationValidationIssue> issues;
        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            std::filesystem::path(GPLATFORM_SOURCE_DIR) / "Levels/Level_1_Foundation/Configuration/Profiles", base, &issues),
            "could not load schema-backed defaults/profile for layering test");

        {
            std::ofstream project(root / "Project.cfg");
            project << "renderer.vsync = false\n";
            project << "jobs.worker_count = 3\n";
        }
        {
            std::ofstream user(root / "User.cfg");
            user << "renderer.vsync = true\n";
            user << "jobs.worker_count = 5\n";
        }

        ConfigurationLayerStack layers(base);
        Require(layers.ApplyFile(root / "Project.cfg", "Project", true, &issues),
            "Project layer failed");
        Require(layers.Effective().GetBool("renderer.vsync", true) == false,
            "Project layer did not override profile/default");
        Require(layers.ApplyFile(root / "User.cfg", "User", true, &issues),
            "User layer failed");
        Require(layers.Effective().GetBool("renderer.vsync", false),
            "User layer did not override Project");
        Require(layers.ApplyCommandLine({"--renderer.vsync=false", "--jobs.worker_count", "9"},
            &issues), "CommandLine layer failed");
        Require(!layers.Effective().GetBool("renderer.vsync", true),
            "CommandLine did not override User");
        Require(layers.Effective().GetInt("jobs.worker_count", 0) == 9,
            "CommandLine key/value syntax did not apply");

        const auto beforeInvalid = layers.Effective().GetInt("jobs.worker_count", 0);
        Require(!layers.ApplyCommandLine({"--jobs.worker_count=999"}, &issues),
            "schema-invalid command-line value was accepted");
        Require(layers.Effective().GetInt("jobs.worker_count", 0) == beforeInvalid,
            "invalid CommandLine layer partially mutated effective configuration");

        const auto beforeMalformed = layers.Effective().GetBool("renderer.vsync", true);
        {
            std::ofstream malformed(root / "Malformed.cfg");
            malformed << "not-a-setting\n";
        }
        Require(!layers.ApplyFile(root / "Malformed.cfg", "Malformed", true, &issues),
            "malformed layer was accepted");
        Require(layers.Effective().GetBool("renderer.vsync", !beforeMalformed) == beforeMalformed,
            "failed file layer changed effective configuration");

        Configuration committed;
        layers.Commit(committed);
        Require(committed.GetInt("jobs.worker_count", 0) == 9,
            "Commit did not publish the composed configuration");
        Require(layers.AppliedSources().size() == 3,
            "applied source trace is incorrect");

        std::filesystem::remove_all(root);
        std::cout << "Configuration layer tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Configuration layer tests failed: " << exception.what() << '\n';
        return 1;
    }
}
