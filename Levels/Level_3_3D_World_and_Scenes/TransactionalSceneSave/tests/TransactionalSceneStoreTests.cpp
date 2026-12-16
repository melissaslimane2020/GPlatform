#include "GPlatform/Scene/TransactionalSceneStore.hpp"
#include "GPlatform/Scene/SceneIntegrity.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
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

    void TestMalformedAndOversizedArchivesAreRejectedBeforeCommit()
    {
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.TransactionalScene.security.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        Scene trusted;
        trusted.id = "trusted-scene";
        trusted.world.CreateEntity("Trusted entity");
        Require(SceneSerializer::Save(trusted, path), "Could not create trusted security-test scene.");

        Scene destination;
        destination.id = "must-remain-unchanged";
        destination.world.CreateEntity("Existing live entity");

        // A modified byte must fail the verified SHA-256 trailer and leave live state untouched.
        {
            std::fstream tampered(path, std::ios::binary | std::ios::in | std::ios::out);
            Require(static_cast<bool>(tampered), "Could not open integrity-tampering fixture.");
            tampered.seekp(25);
            tampered.put('X');
        }
        Require(!SceneSerializer::Load(destination, path), "Tampered archive passed integrity validation.");
        Require(destination.id == "must-remain-unchanged",
            "Tampered archive modified the live destination scene.");
        Require(SceneSerializer::Save(trusted, path), "Could not restore trusted scene after tampering.");

        // A single hostile record must be rejected before getline/parser allocations grow.
        {
            std::ofstream hostile(path, std::ios::binary | std::ios::trunc);
            Require(static_cast<bool>(hostile), "Could not create oversized-record fixture.");
            hostile << "GPLATFORM_SCENE 8\nSCENE \"hostile\" \"Hostile\"\n";
            hostile << "UNKNOWN ";
            for (std::size_t i = 0; i < 1024u * 1024u + 1u; ++i) hostile.put('A');
            hostile << '\n';
        }
        Require(!SceneSerializer::Load(destination, path), "Oversized record was accepted.");
        Require(destination.id == "must-remain-unchanged",
            "Rejected archive modified the live destination scene.");

        // Sparse files are rejected by file-size metadata before checksum allocation.
        {
            std::ofstream oversized(path, std::ios::binary | std::ios::trunc);
            Require(static_cast<bool>(oversized), "Could not create oversized archive fixture.");
            oversized.seekp(static_cast<std::streamoff>(SceneIntegrity::MaximumSceneFileBytes));
            oversized.put('X');
        }
        Require(!SceneIntegrity::Verify(path), "Archive larger than the configured cap was accepted.");
        Require(!SceneSerializer::Load(destination, path), "Oversized archive reached deserialization.");
        Require(destination.id == "must-remain-unchanged",
            "Oversized archive modified the live destination scene.");

        std::filesystem::remove(path, ignored);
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
