#include "GPlatform/Configuration/Configuration.hpp"

#include <array>
#include <chrono>
#include <filesystem>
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
