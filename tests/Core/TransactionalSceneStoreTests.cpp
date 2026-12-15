#include "GPlatform/Scene/TransactionalSceneStore.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace
{
    using namespace GPlatform::Scene;
    void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    void TestCommitCreatesVerifiedRollbackGeneration()
    {
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.TransactionalScene.commit.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        std::filesystem::remove(TransactionalSceneStore::BackupPath(path), ignored);

        Scene first;
        first.id = "transaction-first";
        first.name = L"First";
        first.world.CreateEntity("First generation");
        TransactionalSceneSaveReport firstReport;
        Require(TransactionalSceneStore{}.Save(first, path, &firstReport),
            firstReport.error.empty() ? "Initial transactional save failed." : firstReport.error.c_str());
        Require(firstReport.committed && !firstReport.previousGenerationPreserved,
            "Initial commit reported incorrect transaction state.");

        Scene second;
        second.id = "transaction-second";
        second.name = L"Second";
        second.world.CreateEntity("Second generation");
        TransactionalSceneSaveReport secondReport;
        Require(TransactionalSceneStore{}.Save(second, path, &secondReport),
            secondReport.error.empty() ? "Replacement transactional save failed." : secondReport.error.c_str());
        Require(secondReport.committed && secondReport.previousGenerationPreserved,
            "Replacement did not preserve the previous generation.");

        Scene primary;
        Scene backup;
        Require(SceneSerializer::Load(primary, path) && primary.id == "transaction-second",
            "Committed primary generation could not be read back.");
        Require(SceneSerializer::Load(backup, TransactionalSceneStore::BackupPath(path)) &&
            backup.id == "transaction-first",
            "Rollback generation does not contain the previous committed scene.");

        std::filesystem::remove(path, ignored);
        std::filesystem::remove(TransactionalSceneStore::BackupPath(path), ignored);
    }

    void TestInvalidNewSceneDoesNotReplaceCommittedGeneration()
    {
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.TransactionalScene.failure.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        std::filesystem::remove(TransactionalSceneStore::BackupPath(path), ignored);

        Scene original;
        original.id = "transaction-preserve";
        original.world.CreateEntity("Known good");
        Require(TransactionalSceneStore{}.Save(original, path),
            "Could not establish the known-good primary generation.");

        Scene invalid;
        invalid.id = "transaction-invalid";
        const auto entity = invalid.world.CreateEntity("Invalid audio");
        AudioSourceComponent audio;
        AudioSourceSettings source;
        source.sourceId = "invalid";
        source.assetGuid = "asset";
        source.bus = "master";
        source.volume = -1.0f;
        audio.sources.push_back(source);
        invalid.world.AddComponent<AudioSourceComponent>(entity, std::move(audio));

        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(invalid, path, &report),
            "Invalid scene unexpectedly committed.");
        Scene restored;
        Require(SceneSerializer::Load(restored, path) && restored.id == "transaction-preserve",
            "Failed transaction changed the previously committed primary scene.");
        Require(report.previousGenerationPreserved,
            "Failed transaction did not retain the prior generation as a rollback point.");

        std::filesystem::remove(path, ignored);
        std::filesystem::remove(TransactionalSceneStore::BackupPath(path), ignored);
    }
}

int main()
{
    try
    {
        TestCommitCreatesVerifiedRollbackGeneration();
        std::cout << "PASS transactional scene commit and verified backup\n";
        TestInvalidNewSceneDoesNotReplaceCommittedGeneration();
        std::cout << "PASS failed transaction preserves committed generation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL transactional scene store: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
