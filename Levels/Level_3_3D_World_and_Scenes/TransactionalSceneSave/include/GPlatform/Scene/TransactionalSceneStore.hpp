#pragma once

#include "GPlatform/Scene/SceneSerializer.hpp"

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <system_error>
#include <utility>

namespace GPlatform::Scene
{
    enum class TransactionalSceneSaveStage
    {
        None,
        PathValidation,
        DirectoryCreation,
        DestinationInspection,
        ExistingSceneRead,
        BackupCopy,
        BackupValidation,
        BackupPromotion,
        SceneWrite,
        CommittedReadBack,
        CommittedIdentityValidation,
        RollbackCopy,
        RollbackPromotion,
        RollbackVerification,
        FirstSaveCleanup
    };

    struct TransactionalSceneSaveReport
    {
        std::filesystem::path destination;
        std::filesystem::path backup;
        bool previousGenerationPreserved = false;
        bool committed = false;
        bool rolledBack = false;
        TransactionalSceneSaveStage failureStage = TransactionalSceneSaveStage::None;
        TransactionalSceneSaveStage rollbackStage = TransactionalSceneSaveStage::None;
        std::string error;
    };

    // The optional failure probe is a deterministic test seam. Returning true
    // simulates failure immediately before the named operation; production
    // callers omit it and always execute the real filesystem/serializer path.
    using TransactionalSceneSaveFailureProbe =
        std::function<bool(TransactionalSceneSaveStage)>;

    class TransactionalSceneStore final
    {
    public:
        [[nodiscard]] static std::filesystem::path BackupPath(
            const std::filesystem::path& path)
        {
            return std::filesystem::path(path.native() + L".txn.bak");
        }

        [[nodiscard]] bool Save(const Scene& scene,
            const std::filesystem::path& path,
            TransactionalSceneSaveReport* report = nullptr,
            const TransactionalSceneSaveFailureProbe& fail = {}) const
        {
            const std::lock_guard<std::mutex> lock(PersistenceMutex());
            TransactionalSceneSaveReport local;
            auto& result = report ? *report : local;
            result = {};
            result.destination = path;
            result.backup = BackupPath(path);

            if (path.empty() || Fails(fail, TransactionalSceneSaveStage::PathValidation))
                return Fail(result, TransactionalSceneSaveStage::PathValidation,
                    "Transactional save requires a valid destination path.");

            std::error_code ec;
            const auto parent = path.parent_path();
            if (!parent.empty() &&
                (Fails(fail, TransactionalSceneSaveStage::DirectoryCreation) ||
                    (std::filesystem::create_directories(parent, ec), static_cast<bool>(ec))))
                return Fail(result, TransactionalSceneSaveStage::DirectoryCreation,
                    "Could not create the destination directory: " + ec.message());

            const bool hadPrimary = std::filesystem::exists(path, ec);
            if (Fails(fail, TransactionalSceneSaveStage::DestinationInspection) || ec)
                return Fail(result, TransactionalSceneSaveStage::DestinationInspection,
                    "Could not inspect the existing scene file: " + ec.message());

            std::string previousSceneId;
            if (hadPrimary)
            {
                Scene previous;
                if (Fails(fail, TransactionalSceneSaveStage::ExistingSceneRead) ||
                    !SceneSerializer::Load(previous, path))
                    return Fail(result, TransactionalSceneSaveStage::ExistingSceneRead,
                        "Existing scene is not a verified readable generation; refusing to overwrite it.");
                previousSceneId = previous.id;

                const auto stagedBackup = UniqueSibling(result.backup, L".stage.");
                if (Fails(fail, TransactionalSceneSaveStage::BackupCopy) ||
                    !CopyFileW(path.c_str(), stagedBackup.c_str(), FALSE))
                    return Fail(result, TransactionalSceneSaveStage::BackupCopy,
                        "Could not stage the previous scene generation.");

                Scene backupCheck;
                if (Fails(fail, TransactionalSceneSaveStage::BackupValidation) ||
                    !SceneSerializer::Load(backupCheck, stagedBackup) ||
                    backupCheck.id != previousSceneId)
                {
                    DeleteFileW(stagedBackup.c_str());
                    return Fail(result, TransactionalSceneSaveStage::BackupValidation,
                        "Staged backup failed scene or identity validation; destination was not changed.");
                }
                if (Fails(fail, TransactionalSceneSaveStage::BackupPromotion) ||
                    !MoveFileExW(stagedBackup.c_str(), result.backup.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    DeleteFileW(stagedBackup.c_str());
                    return Fail(result, TransactionalSceneSaveStage::BackupPromotion,
                        "Could not commit the verified rollback generation.");
                }
                result.previousGenerationPreserved = true;
            }

            if (Fails(fail, TransactionalSceneSaveStage::SceneWrite) ||
                !SceneSerializer::Save(scene, path))
                return Fail(result, TransactionalSceneSaveStage::SceneWrite,
                    "Scene serializer failed; the previous primary generation must remain intact.");

            Scene committedCandidate;
            if (Fails(fail, TransactionalSceneSaveStage::CommittedReadBack) ||
                !SceneSerializer::Load(committedCandidate, path))
                return BeginRollback(result, hadPrimary, previousSceneId, fail,
                    TransactionalSceneSaveStage::CommittedReadBack,
                    "The written scene could not be read back; rollback was requested.");

            if (Fails(fail, TransactionalSceneSaveStage::CommittedIdentityValidation) ||
                committedCandidate.id != scene.id)
                return BeginRollback(result, hadPrimary, previousSceneId, fail,
                    TransactionalSceneSaveStage::CommittedIdentityValidation,
                    "The written scene failed identity validation; rollback was requested.");

            result.committed = true;
            return true;
        }

    private:
        static bool Fails(const TransactionalSceneSaveFailureProbe& fail,
            TransactionalSceneSaveStage stage)
        {
            return fail && fail(stage);
        }

        static bool Fail(TransactionalSceneSaveReport& report,
            TransactionalSceneSaveStage stage, std::string message)
        {
            report.failureStage = stage;
            report.error = std::move(message);
            return false;
        }

        static bool BeginRollback(TransactionalSceneSaveReport& report,
            bool hadPrimary, const std::string& previousSceneId,
            const TransactionalSceneSaveFailureProbe& fail,
            TransactionalSceneSaveStage originalFailure, std::string message)
        {
            report.failureStage = originalFailure;
            report.error = std::move(message);
            if (hadPrimary)
            {
                const auto restoreStage = UniqueSibling(report.destination, L".restore.");
                if (Fails(fail, TransactionalSceneSaveStage::RollbackCopy) ||
                    !CopyFileW(report.backup.c_str(), restoreStage.c_str(), FALSE))
                    return RollbackFailed(report, TransactionalSceneSaveStage::RollbackCopy,
                        "Could not stage the verified rollback generation.");

                if (Fails(fail, TransactionalSceneSaveStage::RollbackPromotion) ||
                    !MoveFileExW(restoreStage.c_str(), report.destination.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    DeleteFileW(restoreStage.c_str());
                    return RollbackFailed(report, TransactionalSceneSaveStage::RollbackPromotion,
                        "Could not atomically restore the previous generation.");
                }

                Scene restored;
                report.rolledBack = !Fails(fail, TransactionalSceneSaveStage::RollbackVerification) &&
                    SceneSerializer::Load(restored, report.destination) &&
                    restored.id == previousSceneId;
                if (!report.rolledBack)
                    return RollbackFailed(report, TransactionalSceneSaveStage::RollbackVerification,
                        "The restored generation failed read-back or identity verification.");
            }
            else
            {
                const bool removed = !Fails(fail, TransactionalSceneSaveStage::FirstSaveCleanup) &&
                    (DeleteFileW(report.destination.c_str()) != FALSE ||
                        GetFileAttributesW(report.destination.c_str()) == INVALID_FILE_ATTRIBUTES);
                report.rolledBack = removed;
                if (!removed)
                    return RollbackFailed(report, TransactionalSceneSaveStage::FirstSaveCleanup,
                        "Could not remove the invalid first-save destination.");
            }
            return false;
        }

        static bool RollbackFailed(TransactionalSceneSaveReport& report,
            TransactionalSceneSaveStage stage, const char* message)
        {
            report.rollbackStage = stage;
            report.error += " ";
            report.error += message;
            report.error += " The .txn.bak file is retained when available.";
            return false;
        }

        static std::mutex& PersistenceMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        static std::filesystem::path UniqueSibling(
            const std::filesystem::path& path, const wchar_t* marker)
        {
            static std::atomic_uint64_t sequence{0};
            return std::filesystem::path(path.native() + marker +
                std::to_wstring(GetCurrentProcessId()) + L"." +
                std::to_wstring(GetTickCount64()) + L"." +
                std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed)));
        }
    };
}
