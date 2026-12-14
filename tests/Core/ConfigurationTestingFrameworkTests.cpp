#include "GPlatform/Core/AtomicConfigurationStore.hpp"
#include "GPlatform/Core/ConfigurationLayerStack.hpp"
#include "GPlatform/Core/ConfigurationProfiles.hpp"
#include "GPlatform/Core/EventBus.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void Write(const std::filesystem::path& path, const std::string& bytes)
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(output), "could not create test fixture");
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        Require(static_cast<bool>(output), "could not write test fixture");
    }

    std::string Read(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    void TestCompatibilityAndMigration(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto path = root / "legacy.cfg";
        Write(path,
            "# legacy v1 settings\n"
            "renderer.vsync_enabled = false\n"
            "editor.autosave = true\n"
            "editor.autosave_interval = 30\n"
            "jobs.thread_count = 6\n"
            "plugin.custom_value = retain-me\n");

        ConfigurationMigrationManager migrations;
        ConfigurationMigrationReport report;
        std::vector<ConfigurationValidationIssue> issues;
        Require(migrations.Migrate(path, ConfigurationMigrationManager::CurrentVersion,
            report, &issues), "legacy v1 migration failed");
        Require(report.sourceVersion == 1 && report.targetVersion == 2,
            "migration version metadata is incorrect");
        Require(!report.backupPath.empty() && std::filesystem::exists(report.backupPath),
            "migration did not preserve the original file");
        Require(!report.appliedMigrations.empty(), "migration steps were not reported");

        Configuration migrated;
        Require(migrated.Load(path, &issues), "migrated configuration cannot be loaded");
        Require(migrated.Get("renderer.vsync") == "false", "legacy renderer key was not migrated");
        Require(migrated.Get("editor.auto_save") == "true", "legacy autosave key was not migrated");
        Require(migrated.GetInt("editor.auto_save_interval_seconds", 0) == 30,
            "legacy autosave interval was not migrated");
        Require(migrated.GetInt("jobs.worker_count", 0) == 6, "legacy worker count was not migrated");
        Require(migrated.Get("plugin.custom_value") == "retain-me",
            "unknown extension setting was lost during migration");

        const auto futurePath = root / "future.cfg";
        Write(futurePath, "configuration.version = 999\nrenderer.vsync = true\n");
        ConfigurationMigrationReport futureReport;
        Require(!migrations.Migrate(futurePath, ConfigurationMigrationManager::CurrentVersion,
            futureReport, &issues), "future configuration version was silently downgraded");
    }

    void TestCorruptionAndRecovery(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto path = root / "recover.cfg";
        AtomicConfigurationStore store;
        Configuration first;
        Require(first.Set("generation", "one"), "first generation setup failed");
        Require(store.Save(first, path), "first generation save failed");
        Configuration second;
        Require(second.Set("generation", "two"), "second generation setup failed");
        Require(store.Save(second, path), "second generation save failed");
        Require(std::filesystem::exists(AtomicConfigurationStore::BackupPath(path)),
            "second save did not create a recovery generation");

        Write(path, "# GPLATFORM_ATOMIC_V1 checksum=0000000000000000\ntruncated");
        Configuration recovered;
        AtomicConfigurationReport report;
        std::vector<ConfigurationValidationIssue> issues;
        Require(store.Load(recovered, path, &report, &issues), "corrupt primary did not recover");
        Require(report.source == AtomicConfigurationLoadSource::Backup && report.primaryRestored,
            "recovery did not identify and restore the verified backup");
        Require(recovered.Get("generation") == "one", "recovery returned the wrong committed generation");

        Write(path, "# GPLATFORM_ATOMIC_V1 checksum=0000000000000000\nbroken");
        Write(AtomicConfigurationStore::BackupPath(path),
            "# GPLATFORM_ATOMIC_V1 checksum=0000000000000000\nalso-broken");
        Configuration untouched;
        Require(untouched.Set("sentinel", "unchanged"), "sentinel setup failed");
        Require(!store.Load(untouched, path, &report, &issues),
            "two corrupt generations were accepted");
        Require(untouched.Get("sentinel") == "unchanged",
            "failed recovery partially mutated the destination configuration");
        Require(!issues.empty(), "corruption failure did not produce diagnostics");
        Require(!store.RestoreBackup(path, &report),
            "explicit restore accepted a checksum-invalid backup");
    }

    void TestConcurrentPersistence(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        const auto path = root / "concurrent.cfg";
        AtomicConfigurationStore store;
        Configuration initial;
        Require(initial.Set("writer", "initial"), "concurrency fixture setup failed");
        Require(store.Save(initial, path), "concurrency fixture save failed");

        constexpr int writerCount = 6;
        constexpr int writesPerWriter = 12;
        std::atomic_bool failed{false};
        std::vector<std::thread> workers;
        for (int writer = 0; writer < writerCount; ++writer)
        {
            workers.emplace_back([&, writer] {
                for (int iteration = 0; iteration < writesPerWriter && !failed.load(); ++iteration)
                {
                    Configuration snapshot;
                    if (!snapshot.Set("writer", std::to_string(writer)) ||
                        !snapshot.Set("iteration", std::to_string(iteration)) ||
                        !store.Save(snapshot, path))
                    {
                        failed.store(true);
                        return;
                    }
                }
            });
        }

        std::vector<std::thread> readers;
        for (int reader = 0; reader < 2; ++reader)
        {
            readers.emplace_back([&] {
                for (int iteration = 0; iteration < 30 && !failed.load(); ++iteration)
                {
                    Configuration snapshot;
                    AtomicConfigurationReport report;
                    std::vector<ConfigurationValidationIssue> issues;
                    if (!store.Load(snapshot, path, &report, &issues) ||
                        snapshot.Get("writer").empty() || snapshot.Get("iteration").empty())
                    {
                        failed.store(true);
                        return;
                    }
                }
            });
        }
        for (auto& worker : workers) worker.join();
        for (auto& reader : readers) reader.join();
        Require(!failed.load(), "concurrent save/load produced a failed or partial snapshot");

        Configuration finalSnapshot;
        Require(store.Load(finalSnapshot, path), "final concurrent snapshot could not be loaded");
        const int writer = std::stoi(finalSnapshot.Get("writer"));
        const int iteration = std::stoi(finalSnapshot.Get("iteration"));
        Require(writer >= 0 && writer < writerCount, "final snapshot has an invalid writer id");
        Require(iteration >= 0 && iteration < writesPerWriter,
            "final snapshot has an invalid iteration");
    }

    void TestSystemIntegration(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;
        Configuration configuration;
        EventBus events;
        configuration.SetEventBus(&events);
        int notifications = 0;
        (void)events.Subscribe<ConfigurationBatchChangedEvent>(
            [&](const ConfigurationBatchChangedEvent& event) {
                if (!event.changes.empty()) ++notifications;
            });

        Require(ConfigurationProfileManager::Load(ConfigurationProfile::Editor,
            std::filesystem::path("Config") / "Profiles", configuration),
            "profile manager could not load the shipped Editor profile");

        const auto projectPath = root / "Project.cfg";
        Write(projectPath, "renderer.vsync = false\njobs.worker_count = 3\n");
        ConfigurationLayerStack layers(configuration);
        std::vector<ConfigurationValidationIssue> issues;
        Require(layers.ApplyFile(projectPath, "Project", true, &issues),
            "project layer could not be applied");
        Require(!layers.Effective().GetBool("renderer.vsync", true),
            "effective configuration did not reflect project override");
        layers.Commit(configuration);

        const auto revisionBefore = configuration.Revision();
        Require(configuration.Set("renderer.vsync", "true"),
            "Configuration API rejected a valid runtime update");
        Require(configuration.Revision() == revisionBefore + 1,
            "Configuration API did not advance its revision");
        Require(notifications == 1, "configuration event bus did not publish the committed change");

        const auto persisted = root / "integrated.cfg";
        Require(configuration.Save(persisted, &issues),
            "integrated configuration API save failed");
        Configuration loaded;
        Require(loaded.AttachSchema(configuration.GetSchema(), false, &issues),
            "could not attach the active schema to reload target");
        Require(loaded.Load(persisted, &issues),
            "integrated configuration API reload failed");
        Require(loaded.GetBool("renderer.vsync", false),
            "reloaded value differs from the committed runtime value");
        Require(loaded.GetInt("jobs.worker_count", 0) == 3,
            "layered project value was not persisted through the API");
    }
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() / "gplatform-configuration-testing-framework";
    try
    {
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
        TestCompatibilityAndMigration(root);
        TestCorruptionAndRecovery(root);
        TestConcurrentPersistence(root);
        TestSystemIntegration(root);
        std::filesystem::remove_all(root);
        std::cout << "Configuration testing framework tests passed.\n";
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::filesystem::remove_all(root);
        std::cerr << "Configuration testing framework tests failed: " << exception.what() << '\n';
        return 1;
    }
}
