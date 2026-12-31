#include "GPlatform/Configuration/Configuration.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace GPlatform::Configuration;

namespace
{
void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

ConfigurationSnapshot MakeSnapshot(std::uint64_t revision, std::int64_t workerCount)
{
    ConfigurationSnapshot snapshot;
    snapshot.revision = revision;
    snapshot.values.emplace("jobs.worker_count", ConfigurationValue(workerCount));
    snapshot.values.emplace("renderer.vsync", ConfigurationValue(true));
    return snapshot;
}

void VerifyPrePublicationFailure(ConfigurationSaveStage stage, const std::filesystem::path& root)
{
    const auto directory = root / std::to_string(static_cast<int>(stage));
    std::filesystem::create_directories(directory);
    const auto file = directory / "settings.gpc";

    auto initialStore = CreateFileConfigurationStore(file.string());
    Require(static_cast<bool>(initialStore->Save(MakeSnapshot(1, 4))),
            "initial durable configuration save failed");

    auto faultedStore = CreateFileConfigurationStore(file.string(),
        [stage](ConfigurationSaveStage current) { return current == stage; });
    const auto interrupted = faultedStore->Save(MakeSnapshot(2, 8));
    Require(!interrupted, "injected persistence failure was not reported");

    auto reopenedStore = CreateFileConfigurationStore(file.string());
    const auto recovered = reopenedStore->LoadWithReport();
    Require(static_cast<bool>(recovered), "previous committed snapshot was not recoverable");
    Require(recovered.Value().snapshot.revision == 1,
            "failed pre-publication save replaced the committed revision");
    const auto workerCount = recovered.Value().snapshot.values.find("jobs.worker_count");
    Require(workerCount != recovered.Value().snapshot.values.end(),
            "recovered snapshot lost its typed worker-count setting");
    Require(std::get<std::int64_t>(workerCount->second.Data()) == 4,
            "recovered snapshot contains values from the interrupted save");
}

void VerifyPostPublicationFailure(ConfigurationSaveStage stage, const std::filesystem::path& root)
{
    const auto directory = root / ("post-publication-" +
        std::to_string(static_cast<int>(stage)));
    std::filesystem::create_directories(directory);
    const auto file = directory / "settings.gpc";

    auto initialStore = CreateFileConfigurationStore(file.string());
    Require(static_cast<bool>(initialStore->Save(MakeSnapshot(1, 4))),
            "initial durable configuration save failed");

    auto faultedStore = CreateFileConfigurationStore(file.string(),
        [stage](ConfigurationSaveStage current) { return current == stage; });
    const auto interrupted = faultedStore->Save(MakeSnapshot(2, 8));
    Require(!interrupted, "injected post-publication failure was not reported");

    // The atomic replacement has already happened at these checkpoints.
    // A subsequent load must therefore recover the new primary revision.
    auto reopenedStore = CreateFileConfigurationStore(file.string());
    const auto recovered = reopenedStore->LoadWithReport();
    Require(static_cast<bool>(recovered), "published snapshot was not recoverable");
    Require(recovered.Value().snapshot.revision == 2,
            "recovery discarded the already-published revision");
    Require(recovered.Value().selected_candidate == "primary",
            "recovery did not select the published primary snapshot");
    const auto workerCount = recovered.Value().snapshot.values.find("jobs.worker_count");
    Require(workerCount != recovered.Value().snapshot.values.end(),
            "published snapshot lost its typed worker-count setting");
    Require(std::get<std::int64_t>(workerCount->second.Data()) == 8,
            "recovery returned values from the previous revision");
}

void VerifyCorruptPrimaryFallsBackToBackupAndCanBeHealed(const std::filesystem::path& root)
{
    const auto directory = root / "corrupt-primary-fallback";
    std::filesystem::create_directories(directory);
    const auto file = directory / "settings.gpc";
    auto store = CreateFileConfigurationStore(file.string());
    Require(static_cast<bool>(store->Save(MakeSnapshot(1, 4))), "initial recovery save failed");
    Require(static_cast<bool>(store->Save(MakeSnapshot(2, 8))), "second recovery save failed");
    {
        std::ofstream corrupt(file, std::ios::binary | std::ios::trunc);
        corrupt << "GPCS3\ntruncated-primary";
    }
    auto recoveryStore = CreateFileConfigurationStore(file.string());
    const auto report = recoveryStore->LoadWithReport();
    Require(static_cast<bool>(report), "valid backup was not used after primary corruption");
    Require(report.Value().selected_candidate == "backup", "backup was not selected");
    Require(report.Value().snapshot.revision == 1, "unexpected recovered backup revision");
    Require(report.Value().candidates.size() == 2, "both candidates were not reported");
    Require(!report.Value().candidates[0].accepted &&
            report.Value().candidates[0].candidate == "primary", "corrupt primary was not rejected");
    Require(report.Value().candidates[1].accepted &&
            report.Value().candidates[1].candidate == "backup" &&
            report.Value().candidates[1].revision == 1, "backup report metadata is incorrect");
    Require(static_cast<bool>(recoveryStore->Save(report.Value().snapshot)),
            "saving recovered snapshot did not heal the primary");
    const auto healed = CreateFileConfigurationStore(file.string())->LoadWithReport();
    Require(static_cast<bool>(healed), "healed primary could not be reopened");
    Require(healed.Value().selected_candidate == "primary", "healed primary was not selected");
    Require(healed.Value().snapshot.revision == 1, "healing changed the recovered revision");
    const auto value = healed.Value().snapshot.values.find("jobs.worker_count");
    Require(value != healed.Value().snapshot.values.end() &&
            std::get<std::int64_t>(value->second.Data()) == 4,
            "healed primary lost the recovered typed value");
}
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() /
        ("gplatform-configuration-persistence-failure-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    try
    {
        const std::array stages{
            ConfigurationSaveStage::TemporaryCreated,
            ConfigurationSaveStage::TemporaryWritten,
            ConfigurationSaveStage::TemporaryFlushed,
            ConfigurationSaveStage::BackupCopied,
            ConfigurationSaveStage::BackupFlushed,
            ConfigurationSaveStage::BackupPublished,
            ConfigurationSaveStage::BackupDirectoryFlushed
        };

        for (const auto stage : stages)
            VerifyPrePublicationFailure(stage, root);

        const std::array postPublicationStages{
            ConfigurationSaveStage::PrimaryReplaced,
            ConfigurationSaveStage::PrimaryDirectoryFlushed
        };
        for (const auto stage : postPublicationStages)
            VerifyPostPublicationFailure(stage, root);

        VerifyCorruptPrimaryFallsBackToBackupAndCanBeHealed(root);

        std::filesystem::remove_all(root);
        return 0;
    }
    catch (...)
    {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        throw;
    }
}
