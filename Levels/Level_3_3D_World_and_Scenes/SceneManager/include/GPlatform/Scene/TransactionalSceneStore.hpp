#pragma once

#include "GPlatform/Scene/SceneSerializer.hpp"

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>

namespace GPlatform::Scene
{
    struct TransactionalSceneSaveReport
    {
        std::filesystem::path destination;
        std::filesystem::path backup;
        bool previousGenerationPreserved = false;
        bool committed = false;
        bool rolledBack = false;
        std::string error;
    };

    // Coordinates a complete scene-file transaction around SceneSerializer's
    // same-volume atomic replacement. The previous verified generation is
    // staged before writing; the new generation is read back before success
    // is reported. A failed verification restores the previous generation.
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
            TransactionalSceneSaveReport* report = nullptr) const
        {
            const std::lock_guard<std::mutex> lock(PersistenceMutex());
            TransactionalSceneSaveReport local;
            local.destination = path;
            local.backup = BackupPath(path);
            auto& result = report ? *report : local;
            result = {};
            result.destination = path;
            result.backup = BackupPath(path);

            if (path.empty())
            {
                result.error = "Transactional save requires a destination path.";
                return false;
            }

            std::error_code ec;
            const auto parent = path.parent_path();
            if (!parent.empty())
            {
                std::filesystem::create_directories(parent, ec);
                if (ec)
                {
                    result.error = "Could not create the destination directory: " + ec.message();
                    return false;
                }
            }

            const bool hadPrimary = std::filesystem::exists(path, ec);
            if (ec)
            {
                result.error = "Could not inspect the existing scene file: " + ec.message();
                return false;
            }

            if (hadPrimary)
            {
                Scene previous;
                if (!SceneSerializer::Load(previous, path))
                {
                    result.error = "Existing scene is not a verified readable generation; refusing to overwrite it.";
                    return false;
                }

                const auto stagedBackup = UniqueSibling(result.backup, L".stage.");
                if (!CopyFileW(path.c_str(), stagedBackup.c_str(), FALSE))
                {
                    result.error = "Could not stage the previous scene generation.";
                    return false;
                }
                Scene backupCheck;
                if (!SceneSerializer::Load(backupCheck, stagedBackup))
                {
                    DeleteFileW(stagedBackup.c_str());
                    result.error = "Staged backup failed scene validation; destination was not changed.";
                    return false;
                }
                if (!MoveFileExW(stagedBackup.c_str(), result.backup.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    DeleteFileW(stagedBackup.c_str());
                    result.error = "Could not commit the verified rollback generation.";
                    return false;
                }
                result.previousGenerationPreserved = true;
            }

            if (!SceneSerializer::Save(scene, path))
            {
                result.error = "Scene serializer failed; its atomic write left the prior destination unchanged.";
                return false;
            }

            Scene committedCandidate;
            if (SceneSerializer::Load(committedCandidate, path) &&
                committedCandidate.id == scene.id)
            {
                result.committed = true;
                return true;
            }

            result.error = "The written scene failed read-back validation; rollback was requested.";
            if (hadPrimary)
            {
                const auto restoreStage = UniqueSibling(path, L".restore.");
                if (CopyFileW(result.backup.c_str(), restoreStage.c_str(), FALSE) &&
                    MoveFileExW(restoreStage.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    Scene restored;
                    result.rolledBack = SceneSerializer::Load(restored, path);
                }
                else
                {
                    DeleteFileW(restoreStage.c_str());
                }
            }
            else
            {
                result.rolledBack = DeleteFileW(path.c_str()) != FALSE ||
                    GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
            }

            if (!result.rolledBack)
                result.error += " Rollback could not be verified; the .txn.bak file remains available.";
            return false;
        }

    private:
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
