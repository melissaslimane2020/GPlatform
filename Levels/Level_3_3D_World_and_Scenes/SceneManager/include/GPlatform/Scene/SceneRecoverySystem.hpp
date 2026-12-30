#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace GPlatform::Scene
{
    struct SceneRecoveryResult
    {
        bool success = false;
        bool recovered = false;
        std::filesystem::path source;
        std::string error;
        std::size_t candidatesChecked = 0;
        explicit operator bool() const noexcept { return success; }
    };

    // Disk-backed recovery journal for scenes. Checkpoints are complete, independently
    // parseable .gscene files; a candidate is never activated until deserialization and
    // hierarchy validation succeed. Recovery preserves the currently active scene if
    // every checkpoint is invalid.
    class SceneRecoverySystem final
    {
    public:
        explicit SceneRecoverySystem(std::size_t retainedCheckpoints = 5) noexcept
            : m_retained(std::max<std::size_t>(1, retainedCheckpoints)) {}

        [[nodiscard]] std::filesystem::path RecoveryDirectory(
            const std::filesystem::path& scenePath) const
        {
            return scenePath.parent_path() /
                (scenePath.filename().wstring() + L".recovery");
        }

        [[nodiscard]] SceneRecoveryResult CreateCheckpoint(
            const Scene& scene, const std::filesystem::path& scenePath) const
        {
            if (scene.id.empty()) return Failure("Cannot checkpoint a scene without a stable ID.");
            if (scenePath.empty()) return Failure("Scene path is empty.");
            const auto directory = RecoveryDirectory(scenePath);
            std::error_code ec;
            std::filesystem::create_directories(directory, ec);
            if (ec) return Failure("Cannot create recovery directory: " + ec.message());

            const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            const auto finalPath = directory / ("checkpoint-" + std::to_string(stamp) + ".gscene");
            const auto tempPath = finalPath.string() + ".pending";

            if (!SceneSerializer::Save(scene, tempPath))
                return Failure("Scene serializer could not write the recovery checkpoint.");

            Scene verified;
            if (!SceneSerializer::Load(verified, tempPath) || verified.id != scene.id)
            {
                std::filesystem::remove(tempPath, ec);
                return Failure("New recovery checkpoint failed read-back validation.");
            }
            WorldHierarchyManager hierarchy(verified.world);
            if (!hierarchy.Validate().IsValid())
            {
                std::filesystem::remove(tempPath, ec);
                return Failure("New recovery checkpoint contains an invalid hierarchy.");
            }

            std::filesystem::rename(tempPath, finalPath, ec);
            if (ec)
            {
                std::filesystem::remove(tempPath, ec);
                return Failure("Cannot commit recovery checkpoint: " + ec.message());
            }
            Prune(directory);
            return {true, false, finalPath, {}, 1};
        }

        // Called before replacing the primary scene file. The old committed file is
        // checkpointed first, so a later failed/corrupt write still has a recovery copy.
        [[nodiscard]] SceneRecoveryResult CheckpointFile(
            const std::filesystem::path& scenePath) const
        {
            if (scenePath.empty()) return Failure("Scene path is empty.");
            Scene current;
            if (!SceneSerializer::Load(current, scenePath))
                return Failure("The existing scene cannot be checkpointed because it is invalid.");
            return CreateCheckpoint(current, scenePath);
        }

        [[nodiscard]] SceneRecoveryResult Recover(
            SceneManager& manager, const std::filesystem::path& scenePath) const
        {
            if (scenePath.empty()) return Failure("Scene path is empty.");
            std::vector<std::filesystem::path> candidates;
            const auto directory = RecoveryDirectory(scenePath);
            std::error_code ec;
            if (std::filesystem::exists(directory, ec) && !ec)
            {
                for (std::filesystem::directory_iterator it(directory, ec), end;
                     !ec && it != end; it.increment(ec))
                {
                    if (it->is_regular_file() && it->path().extension() == L".gscene")
                        candidates.push_back(it->path());
                }
            }
            if (ec) return Failure("Cannot enumerate recovery checkpoints: " + ec.message());

            // The primary file is tried first. If it is corrupt, the newest checkpoint
            // is attempted next; a failed candidate never mutates SceneManager.
            candidates.insert(candidates.begin(), scenePath);
            std::stable_sort(candidates.begin() + 1, candidates.end(),
                [](const auto& a, const auto& b) {
                    std::error_code ea, eb;
                    const auto ta = std::filesystem::last_write_time(a, ea);
                    const auto tb = std::filesystem::last_write_time(b, eb);
                    if (ea) return false;
                    if (eb) return true;
                    return ta > tb;
                });

            SceneRecoveryResult result;
            for (const auto& candidatePath : candidates)
            {
                ++result.candidatesChecked;
                Scene candidate;
                if (!SceneSerializer::Load(candidate, candidatePath) || candidate.id.empty())
                    continue;
                WorldHierarchyManager hierarchy(candidate.world);
                if (!hierarchy.Validate().IsValid())
                    continue;

                bool activated = false;
                if (manager.GetCurrentScene())
                    activated = manager.ReplaceCurrentScene(std::move(candidate));
                else
                    activated = manager.ActivateLoadedScene(std::move(candidate), scenePath);
                if (!activated)
                    return Failure("A valid recovery candidate was parsed but could not be activated.");

                result.success = true;
                result.recovered = candidatePath != scenePath;
                result.source = candidatePath;
                return result;
            }
            result.error = "No valid primary scene or recovery checkpoint was found; the active scene was left unchanged.";
            return result;
        }

        [[nodiscard]] std::size_t RetainedCheckpointCount() const noexcept { return m_retained; }

    private:
        std::size_t m_retained;

        static SceneRecoveryResult Failure(std::string message)
        {
            SceneRecoveryResult result;
            result.error = std::move(message);
            return result;
        }

        void Prune(const std::filesystem::path& directory) const
        {
            std::vector<std::filesystem::directory_entry> entries;
            std::error_code ec;
            for (std::filesystem::directory_iterator it(directory, ec), end;
                 !ec && it != end; it.increment(ec))
                if (it->is_regular_file() && it->path().extension() == L".gscene")
                    entries.push_back(*it);
            if (ec) return;
            std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
                std::error_code ea, eb;
                const auto ta = a.last_write_time(ea);
                const auto tb = b.last_write_time(eb);
                if (ea) return false;
                if (eb) return true;
                return ta > tb;
            });
            for (std::size_t i = m_retained; i < entries.size(); ++i)
            {
                std::error_code ignored;
                std::filesystem::remove(entries[i].path(), ignored);
            }
        }
    };
}
