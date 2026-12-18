#include "GPlatform/Scene/TransactionalSceneStore.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    std::filesystem::path NewPath(const char* label)
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        return std::filesystem::temp_directory_path() /
            (std::string("GPlatform.TransactionalScene.") + label + "." +
                std::to_string(nonce) + ".gscene");
    }

    void RemovePair(const std::filesystem::path& path)
    {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        std::filesystem::remove(TransactionalSceneStore::BackupPath(path), ignored);
    }

    Scene MakeScene(const std::string& id, const wchar_t* name)
    {
        Scene scene;
        scene.id = id;
        scene.name = name;
        scene.world.CreateEntity("transaction test entity");
        return scene;
    }

    auto FailAt(TransactionalSceneSaveStage expected)
    {
        return [expected](TransactionalSceneSaveStage actual) { return actual == expected; };
    }

    void RequireScene(const std::filesystem::path& path, const std::string& id,
        const char* message)
    {
        Scene loaded;
        Require(SceneSerializer::Load(loaded, path) && loaded.id == id, message);
    }

    void TestPreflightFailures()
    {
        const auto scene = MakeScene("preflight", L"Preflight");
        for (const auto stage : { TransactionalSceneSaveStage::PathValidation,
            TransactionalSceneSaveStage::DirectoryCreation,
            TransactionalSceneSaveStage::DestinationInspection })
        {
            const auto path = stage == TransactionalSceneSaveStage::DirectoryCreation
                ? NewPath("missing-parent") / "nested" / "scene.gscene"
                : NewPath("preflight");
            TransactionalSceneSaveReport report;
            Require(!TransactionalSceneStore{}.Save(scene, path, &report, FailAt(stage)),
                "Injected preflight failure was ignored.");
            Require(report.failureStage == stage && !report.committed,
                "Preflight failure stage was not reported precisely.");
            RemovePair(path);
        }
    }

    void TestCommitAndBackup()
    {
        const auto path = NewPath("commit");
        RemovePair(path);
        const auto first = MakeScene("first-generation", L"First");
        const auto second = MakeScene("second-generation", L"Second");
        TransactionalSceneSaveReport firstReport;
        Require(TransactionalSceneStore{}.Save(first, path, &firstReport), "Initial save failed.");
        Require(firstReport.committed && !firstReport.previousGenerationPreserved,
            "Initial commit reported incorrect state.");
        TransactionalSceneSaveReport secondReport;
        Require(TransactionalSceneStore{}.Save(second, path, &secondReport), "Replacement save failed.");
        Require(secondReport.committed && secondReport.previousGenerationPreserved,
            "Replacement did not preserve the prior generation.");
        RequireScene(path, "second-generation", "Committed primary is not the new generation.");
        RequireScene(TransactionalSceneStore::BackupPath(path), "first-generation",
            "Backup is not the immediately previous generation.");
        RemovePair(path);
    }

    void TestWriteFailurePreservesPrimary()
    {
        const auto path = NewPath("write-failure");
        RemovePair(path);
        Require(TransactionalSceneStore{}.Save(MakeScene("trusted-before-write", L"Trusted"), path),
            "Could not create baseline.");
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("never-written", L"Replacement"), path,
            &report, FailAt(TransactionalSceneSaveStage::SceneWrite)),
            "Injected write failure was ignored.");
        Require(report.failureStage == TransactionalSceneSaveStage::SceneWrite &&
            report.previousGenerationPreserved && !report.committed,
            "Write failure report is incomplete.");
        RequireScene(path, "trusted-before-write", "Write failure changed the primary scene.");
        RequireScene(TransactionalSceneStore::BackupPath(path), "trusted-before-write",
            "Write failure did not retain the backup.");
        RemovePair(path);
    }

    void TestExistingReadFailureRefusesOverwrite()
    {
        const auto path = NewPath("existing-read-failure");
        RemovePair(path);
        Require(SceneSerializer::Save(MakeScene("trusted-corrupt", L"Trusted"), path),
            "Could not create read-failure fixture.");
        {
            std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
            Require(static_cast<bool>(file), "Could not open corruption fixture.");
            file.seekp(24);
            file.put('X');
        }
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("must-not-overwrite", L"Replacement"),
            path, &report), "Unreadable existing primary was overwritten.");
        Require(report.failureStage == TransactionalSceneSaveStage::ExistingSceneRead &&
            !report.previousGenerationPreserved && !report.committed,
            "Existing read failure was reported incorrectly.");
        Require(!std::filesystem::exists(TransactionalSceneStore::BackupPath(path)),
            "Backup was created from an unreadable primary.");
        RemovePair(path);
    }

    void TestBackupPreparationFailuresPreservePrimary()
    {
        for (const auto stage : { TransactionalSceneSaveStage::BackupCopy,
            TransactionalSceneSaveStage::BackupValidation,
            TransactionalSceneSaveStage::BackupPromotion })
        {
            const auto path = NewPath("backup-stage");
            RemovePair(path);
            Require(TransactionalSceneStore{}.Save(MakeScene("backup-baseline", L"Baseline"), path),
                "Could not create backup-stage baseline.");
            TransactionalSceneSaveReport report;
            Require(!TransactionalSceneStore{}.Save(MakeScene("backup-replacement", L"Replacement"),
                path, &report, FailAt(stage)), "Injected backup failure was ignored.");
            Require(report.failureStage == stage && !report.committed,
                "Backup failure stage was not reported precisely.");
            RequireScene(path, "backup-baseline", "Backup preparation failure changed the primary.");
            RemovePair(path);
        }
    }

    void TestReadBackAndIdentityFailuresRollBack()
    {
        for (const auto stage : { TransactionalSceneSaveStage::CommittedReadBack,
            TransactionalSceneSaveStage::CommittedIdentityValidation })
        {
            const auto path = NewPath("post-write-failure");
            RemovePair(path);
            Require(TransactionalSceneStore{}.Save(MakeScene("post-write-original", L"Original"), path),
                "Could not create post-write baseline.");
            TransactionalSceneSaveReport report;
            Require(!TransactionalSceneStore{}.Save(MakeScene("post-write-new", L"New"),
                path, &report, FailAt(stage)), "Injected post-write failure was ignored.");
            Require(report.failureStage == stage && report.rolledBack && !report.committed,
                "Post-write failure did not report its stage and verified rollback.");
            RequireScene(path, "post-write-original", "Post-write failure did not restore the previous scene.");
            RemovePair(path);
        }
    }

    void TestRollbackCopyAndPromotionFailuresRetainBackup()
    {
        for (const auto rollbackStage : { TransactionalSceneSaveStage::RollbackCopy,
            TransactionalSceneSaveStage::RollbackPromotion })
        {
            const auto path = NewPath("rollback-stage");
            RemovePair(path);
            Require(TransactionalSceneStore{}.Save(MakeScene("rollback-original", L"Original"), path),
                "Could not create rollback baseline.");
            const auto fail = [rollbackStage](TransactionalSceneSaveStage stage)
            {
                return stage == TransactionalSceneSaveStage::CommittedIdentityValidation ||
                    stage == rollbackStage;
            };
            TransactionalSceneSaveReport report;
            Require(!TransactionalSceneStore{}.Save(MakeScene("rollback-new", L"New"), path, &report, fail),
                "Injected rollback failure was ignored.");
            Require(report.failureStage == TransactionalSceneSaveStage::CommittedIdentityValidation &&
                report.rollbackStage == rollbackStage && !report.rolledBack && !report.committed,
                "Primary and rollback failures were not reported independently.");
            RequireScene(TransactionalSceneStore::BackupPath(path), "rollback-original",
                "Failed rollback discarded the last verified recovery generation.");
            RemovePair(path);
        }
    }

    void TestRollbackVerificationFailureIsNotReportedAsSuccess()
    {
        const auto path = NewPath("rollback-verification");
        RemovePair(path);
        Require(TransactionalSceneStore{}.Save(MakeScene("verify-original", L"Original"), path),
            "Could not create rollback-verification baseline.");
        const auto fail = [](TransactionalSceneSaveStage stage)
        {
            return stage == TransactionalSceneSaveStage::CommittedReadBack ||
                stage == TransactionalSceneSaveStage::RollbackVerification;
        };
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("verify-new", L"New"), path, &report, fail),
            "Injected rollback verification failure was ignored.");
        Require(report.failureStage == TransactionalSceneSaveStage::CommittedReadBack &&
            report.rollbackStage == TransactionalSceneSaveStage::RollbackVerification &&
            !report.rolledBack, "Unverified rollback was reported as successful.");
        RequireScene(path, "verify-original", "Rollback did not restore the original bytes.");
        RequireScene(TransactionalSceneStore::BackupPath(path), "verify-original",
            "Rollback verification failure lost the backup.");
        RemovePair(path);
    }

    void TestFirstSaveReadBackFailureRemovesInvalidDestination()
    {
        const auto path = NewPath("first-save-cleanup");
        RemovePair(path);
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("first-save-new", L"New"), path,
            &report, FailAt(TransactionalSceneSaveStage::CommittedReadBack)),
            "Injected first-save read-back failure was ignored.");
        Require(report.failureStage == TransactionalSceneSaveStage::CommittedReadBack &&
            report.rolledBack && !std::filesystem::exists(path),
            "Invalid first-save destination was not removed and reported.");
        RemovePair(path);
    }
    void TestFirstSaveCleanupFailureIsReported()
    {
        const auto path = NewPath("first-save-cleanup-failure");
        RemovePair(path);
        const auto fail = [](TransactionalSceneSaveStage stage)
        {
            return stage == TransactionalSceneSaveStage::CommittedReadBack ||
                stage == TransactionalSceneSaveStage::FirstSaveCleanup;
        };
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("cleanup-failure", L"New"),
            path, &report, fail), "Injected first-save cleanup failure was ignored.");
        Require(report.failureStage == TransactionalSceneSaveStage::CommittedReadBack &&
            report.rollbackStage == TransactionalSceneSaveStage::FirstSaveCleanup &&
            !report.rolledBack && std::filesystem::exists(path),
            "Failed first-save cleanup was reported as a successful rollback.");
        RemovePair(path);
    }

    void TestRollbackRejectsWrongGenerationIdentity()
    {
        const auto path = NewPath("rollback-wrong-identity");
        RemovePair(path);
        Require(TransactionalSceneStore{}.Save(MakeScene("identity-baseline", L"Baseline"), path),
            "Could not create wrong-identity rollback baseline.");
        const auto corruptBackup = MakeScene("different-backup-generation", L"Wrong backup");
        const auto fail = [&](TransactionalSceneSaveStage stage)
        {
            if (stage != TransactionalSceneSaveStage::CommittedReadBack)
                return false;
            Require(SceneSerializer::Save(corruptBackup, TransactionalSceneStore::BackupPath(path)),
                "Could not corrupt rollback identity fixture.");
            return true;
        };
        TransactionalSceneSaveReport report;
        Require(!TransactionalSceneStore{}.Save(MakeScene("identity-new", L"New"), path, &report, fail),
            "Injected post-write failure was ignored.");
        Require(report.failureStage == TransactionalSceneSaveStage::CommittedReadBack &&
            report.rollbackStage == TransactionalSceneSaveStage::RollbackVerification &&
            !report.rolledBack,
            "Rollback accepted a readable backup with the wrong scene identity.");
        RequireScene(path, "different-backup-generation",
            "Wrong-identity rollback fixture was not restored for verification.");
        RemovePair(path);
    }

}

int main()
{
    try
    {
        TestPreflightFailures();
        std::cout << "PASS path, directory, and destination inspection failures\n";
        TestCommitAndBackup();
        std::cout << "PASS commit and backup preservation\n";
        TestWriteFailurePreservesPrimary();
        std::cout << "PASS write failure preservation\n";
        TestExistingReadFailureRefusesOverwrite();
        std::cout << "PASS existing-scene read failure\n";
        TestBackupPreparationFailuresPreservePrimary();
        std::cout << "PASS backup copy, validation, and promotion failures\n";
        TestReadBackAndIdentityFailuresRollBack();
        std::cout << "PASS committed read-back and identity validation failures\n";
        TestRollbackCopyAndPromotionFailuresRetainBackup();
        std::cout << "PASS rollback copy and promotion failures\n";
        TestRollbackVerificationFailureIsNotReportedAsSuccess();
        std::cout << "PASS rollback verification failure reporting\n";
        TestFirstSaveReadBackFailureRemovesInvalidDestination();
        std::cout << "PASS first-save cleanup after read-back failure\n";
        TestFirstSaveCleanupFailureIsReported();
        std::cout << "PASS failed first-save cleanup reporting\n";
        TestRollbackRejectsWrongGenerationIdentity();
        std::cout << "PASS rollback rejects wrong generation identity\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL transactional scene store: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
