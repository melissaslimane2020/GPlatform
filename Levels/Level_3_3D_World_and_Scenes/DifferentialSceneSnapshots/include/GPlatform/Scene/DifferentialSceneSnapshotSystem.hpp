#pragma once

#include "GPlatform/Scene/IncrementalWorldSerializer.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct DifferentialSceneSnapshotInfo
    {
        std::string id;
        std::string sceneId;
        std::string parentSnapshotId;
        std::uint64_t sourceCursor = 0;
        std::uint64_t checksum = 0;
        std::size_t changedEntities = 0;
        std::size_t deletedEntities = 0;
        std::size_t payloadBytes = 0;
        bool baseline = false;
    };

    struct DifferentialSceneSnapshotResult
    {
        bool success = false;
        std::string error;
        DifferentialSceneSnapshotInfo snapshot;
        explicit operator bool() const noexcept { return success; }
    };

    // In-memory, entity-granular snapshot chains. The first capture is a baseline
    // delta from cursor zero; subsequent captures contain only journaled changes.
    // A snapshot is immutable after publication and is replayed into a staging
    // World before the destination Scene is replaced.
    class DifferentialSceneSnapshotSystem final
    {
    public:
        explicit DifferentialSceneSnapshotSystem(const WorldSerializer& serializer) noexcept
            : m_serializer(&serializer) {}

        [[nodiscard]] DifferentialSceneSnapshotResult Capture(
            const Scene& scene, std::string snapshotId)
        {
            if (!m_serializer) return Failure("Snapshot system has no world serializer.");
            if (scene.id.empty()) return Failure("Cannot snapshot a scene without a stable ID.");
            if (snapshotId.empty()) return Failure("Snapshot ID cannot be empty.");

            auto& history = m_histories[scene.id];
            if (history.byId.count(snapshotId))
                return Failure("Snapshot ID already exists in this scene history.");
            if (history.initialized && history.sourceWorldId != scene.world.GetWorldId())
                return Failure("The source World changed; begin a new snapshot history before capturing.");
            if (history.initialized && scene.world.GetChangeCursor() < history.cursor)
                return Failure("The source World change cursor moved backwards; begin a new snapshot history.");

            std::ostringstream output(std::ios::out | std::ios::binary);
            IncrementalSerializationStats stats;
            std::string error;
            if (!IncrementalWorldSerializer::SaveDelta(scene.world, *m_serializer,
                    history.initialized ? history.cursor : 0, output, &stats, &error))
                return Failure("Could not capture scene delta: " + error);

            StoredSnapshot stored;
            stored.info.id = std::move(snapshotId);
            stored.info.sceneId = scene.id;
            stored.info.parentSnapshotId = history.snapshots.empty()
                ? std::string{} : history.snapshots.back().info.id;
            stored.info.sourceCursor = stats.toCursor;
            stored.info.checksum = Hash(output.str());
            stored.info.changedEntities = stats.changedEntities;
            stored.info.deletedEntities = stats.deletedEntities;
            stored.info.payloadBytes = output.str().size();
            stored.info.baseline = history.snapshots.empty();
            stored.delta = output.str();

            history.cursor = stats.toCursor;
            history.sourceWorldId = scene.world.GetWorldId();
            history.initialized = true;
            history.byId.emplace(stored.info.id, history.snapshots.size());
            history.snapshots.push_back(std::move(stored));
            return {true, {}, history.snapshots.back().info};
        }

        [[nodiscard]] bool Restore(Scene& destination, const std::string& snapshotId,
            std::string* error = nullptr) const
        {
            try
            {
                if (!m_serializer) throw std::runtime_error("Snapshot system has no world serializer.");
                const auto historyIt = m_histories.find(destination.id);
                if (historyIt == m_histories.end())
                    throw std::runtime_error("No snapshot history exists for the destination scene.");
                const auto targetIt = historyIt->second.byId.find(snapshotId);
                if (targetIt == historyIt->second.byId.end())
                    throw std::runtime_error("Requested snapshot does not exist in this scene history.");

                const auto& snapshots = historyIt->second.snapshots;
                std::vector<const StoredSnapshot*> chain;
                const StoredSnapshot* current = &snapshots[targetIt->second];
                while (current)
                {
                    chain.push_back(current);
                    if (current->info.parentSnapshotId.empty()) break;
                    const auto parent = historyIt->second.byId.find(current->info.parentSnapshotId);
                    if (parent == historyIt->second.byId.end())
                        throw std::runtime_error("Snapshot chain is incomplete; a parent delta is missing.");
                    current = &snapshots[parent->second];
                    if (chain.size() > snapshots.size())
                        throw std::runtime_error("Snapshot chain contains a cycle.");
                }
                std::reverse(chain.begin(), chain.end());
                if (chain.empty() || !chain.front()->info.baseline)
                    throw std::runtime_error("Snapshot chain has no valid baseline.");

                World candidate;
                std::uint64_t cursor = 0;
                for (const StoredSnapshot* snapshot : chain)
                {
                    if (Hash(snapshot->delta) != snapshot->info.checksum)
                        throw std::runtime_error("Snapshot delta checksum mismatch: " + snapshot->info.id);
                    std::istringstream input(snapshot->delta, std::ios::in | std::ios::binary);
                    std::string applyError;
                    if (!IncrementalWorldSerializer::ApplyDelta(candidate, *m_serializer,
                            cursor, input, &applyError))
                        throw std::runtime_error("Could not replay snapshot " + snapshot->info.id + ": " + applyError);
                    if (cursor != snapshot->info.sourceCursor)
                        throw std::runtime_error("Snapshot cursor does not match its recorded metadata.");
                }

                WorldHierarchyManager hierarchy(candidate);
                const auto validation = hierarchy.Validate();
                if (!validation.IsValid())
                    throw std::runtime_error("Reconstructed scene hierarchy is invalid: " + validation.errors.front());

                Core::EventBus* events = destination.world.GetEventBus();
                candidate.SetEventBus(events);
                destination.world = std::move(candidate);
                destination.dirty = true;
                if (error) error->clear();
                return true;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return false;
            }
        }

        [[nodiscard]] std::vector<DifferentialSceneSnapshotInfo> List(
            const std::string& sceneId) const
        {
            std::vector<DifferentialSceneSnapshotInfo> result;
            const auto found = m_histories.find(sceneId);
            if (found == m_histories.end()) return result;
            result.reserve(found->second.snapshots.size());
            for (const auto& snapshot : found->second.snapshots)
                result.push_back(snapshot.info);
            return result;
        }

        [[nodiscard]] bool RemoveLeaf(const std::string& sceneId,
            const std::string& snapshotId, std::string* error = nullptr)
        {
            const auto found = m_histories.find(sceneId);
            if (found == m_histories.end() || found->second.snapshots.empty())
            {
                if (error) *error = "Scene snapshot history does not exist.";
                return false;
            }
            auto& history = found->second;
            if (history.snapshots.back().info.id != snapshotId)
            {
                if (error) *error = "Only the newest leaf snapshot can be removed without breaking descendants.";
                return false;
            }
            history.byId.erase(snapshotId);
            history.snapshots.pop_back();
            if (history.snapshots.empty())
            {
                history.cursor = 0;
                history.sourceWorldId = 0;
                history.initialized = false;
                m_histories.erase(found);
            }
            else
            {
                history.cursor = history.snapshots.back().info.sourceCursor;
            }
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] bool ClearHistory(const std::string& sceneId) noexcept
        {
            return m_histories.erase(sceneId) != 0;
        }

    private:
        struct StoredSnapshot
        {
            DifferentialSceneSnapshotInfo info;
            std::string delta;
        };
        struct History
        {
            std::uint64_t sourceWorldId = 0;
            std::uint64_t cursor = 0;
            bool initialized = false;
            std::vector<StoredSnapshot> snapshots;
            std::map<std::string, std::size_t> byId;
        };

        const WorldSerializer* m_serializer = nullptr;
        std::map<std::string, History> m_histories;

        [[nodiscard]] static std::uint64_t Hash(const std::string& bytes) noexcept
        {
            std::uint64_t hash = 14695981039346656037ull;
            for (const unsigned char byte : bytes)
            {
                hash ^= byte;
                hash *= 1099511628211ull;
            }
            return hash;
        }

        [[nodiscard]] static DifferentialSceneSnapshotResult Failure(std::string reason)
        {
            return {false, std::move(reason), {}};
        }
    };
}
