#include "GPlatform/Core/AtomicConfigurationStore.hpp"

#include <Windows.h>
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

    std::string Read(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }
}

int main()
{
    using namespace GPlatform::Core;
    const auto root = std::filesystem::temp_directory_path() /
        ("gplatform-atomic-config-" + std::to_string(GetCurrentProcessId()));
    const auto path = root / "Engine.cfg";
    try
    {
        std::filesystem::remove_all(root);
        Configuration first;
        Require(first.Set("renderer.backend", "d3d11"), "could not set first value");
        Require(first.Set("audio.volume", "0.75"), "could not set second value");

        AtomicConfigurationStore store;
        AtomicConfigurationReport report;
        std::vector<ConfigurationValidationIssue> issues;
        Require(store.Save(first, path, &report, &issues), "first atomic save failed");
        Require(std::filesystem::exists(path), "primary file was not created");
        Require(!std::filesystem::exists(AtomicConfigurationStore::BackupPath(path)),
            "first save unexpectedly created a backup");

        Configuration second;
        Require(second.Set("renderer.backend", "vulkan"), "could not set updated value");
        Require(second.Set("audio.volume", "0.25"), "could not set updated volume");
        Require(store.Save(second, path, &report, &issues), "second atomic save failed");
        Require(report.backupCreated, "previous generation was not backed up");
        Require(std::filesystem::exists(AtomicConfigurationStore::BackupPath(path)),
            "backup file is missing");

        // Simulate a torn/corrupt primary. Load must use the verified prior generation.
        {
            std::ofstream corrupt(path, std::ios::binary | std::ios::trunc);
            corrupt << "# GPLATFORM_ATOMIC_V1 checksum=0000000000000000\npartial write";
        }
        Configuration recovered;
        Require(store.Load(recovered, path, &report, &issues), "backup recovery failed");
        Require(report.source == AtomicConfigurationLoadSource::Backup,
            "recovery did not report backup as its source");
        Require(report.primaryRestored, "recovered primary was not repaired");
        Require(recovered.Get("renderer.backend") == "d3d11",
            "backup did not restore the previous setting generation");
        Require(recovered.Get("audio.volume") == "0.75",
            "backup restored an incomplete configuration");

        // A healthy primary must take precedence over the backup.
        Configuration latest;
        Require(store.Load(latest, path, &report, &issues), "restored primary could not be loaded");
        Require(report.source == AtomicConfigurationLoadSource::Primary,
            "restored primary was not preferred");

        // Legacy plain-text settings remain readable and are upgraded on load.
        const auto legacyPath = root / "legacy.cfg";
        {
            std::ofstream legacy(legacyPath, std::ios::binary | std::ios::trunc);
            legacy << "editor.language = ar\n";
        }
        Configuration legacyConfiguration;
        Require(legacyConfiguration.Load(legacyPath, &issues), "legacy configuration was not accepted");
        Require(legacyConfiguration.Get("editor.language") == "ar",
            "legacy configuration value was not loaded");
        Require(Read(legacyPath).rfind("# GPLATFORM_ATOMIC_V1 checksum=", 0) != 0,
            "loading a legacy profile unexpectedly modified its source file");
        Require(legacyConfiguration.Save(legacyPath, &issues),
            "legacy configuration could not be saved atomically");
        Require(Read(legacyPath).rfind("# GPLATFORM_ATOMIC_V1 checksum=", 0) == 0,
            "legacy configuration was not upgraded on explicit save");
        Require(std::filesystem::exists(AtomicConfigurationStore::BackupPath(legacyPath)),
            "legacy configuration was not backed up before upgrade");

        // Configuration::Save/Load are wired to the atomic store, not a parallel API.
        const auto directPath = root / "direct.cfg";
        Configuration directFirst;
        Require(directFirst.Set("editor.theme", "dark"), "could not set direct API first value");
        Require(directFirst.Save(directPath, &issues), "Configuration::Save did not use atomic persistence");
        Configuration directSecond;
        Require(directSecond.Set("editor.theme", "light"), "could not set direct API second value");
        Require(directSecond.Save(directPath, &issues), "second Configuration::Save failed");
        {
            std::ofstream damaged(directPath, std::ios::binary | std::ios::trunc);
            damaged << "incomplete";
        }
        Configuration directRecovered;
        Require(directRecovered.Load(directPath, &issues), "Configuration::Load did not recover its backup");
        Require(directRecovered.Get("editor.theme") == "dark",
            "Configuration::Load did not restore the last committed generation");

        // Explicit restoration uses only a checksum-verified backup.
        Require(store.RestoreBackup(path, &report), "explicit backup restore failed");
        Require(report.primaryRestored, "explicit restore was not reported");
        Require(!Read(path).empty(), "restored primary is empty");

        std::filesystem::remove_all(root);
        std::cout << "Atomic configuration persistence tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::filesystem::remove_all(root);
        std::cerr << "Atomic configuration persistence tests failed: " << exception.what() << '\n';
        return 1;
    }
}
