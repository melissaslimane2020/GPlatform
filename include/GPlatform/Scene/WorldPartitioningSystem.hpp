#pragma once

#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Scene/WorldRegionKey.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct WorldPartitionConfig
    {
        // Partitions are axis-aligned in the world's X/Z plane. Y remains part
        // of entity transforms and is intentionally not used for region keys.
        double regionSize = 128.0;
        double originX = 0.0;
        double originZ = 0.0;
    };

    struct WorldPartitionAabb
    {
        double minX = 0.0;
        double minZ = 0.0;
        double maxX = 0.0;
        double maxZ = 0.0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return std::isfinite(minX) && std::isfinite(minZ) &&
                std::isfinite(maxX) && std::isfinite(maxZ) &&
                minX <= maxX && minZ <= maxZ;
        }
    };

    struct WorldPartitionRegion
    {
        WorldRegionKey key{};
        WorldPartitionAabb bounds{};
        std::vector<EntityHandle> entities;
    };

    struct WorldPartitionStats
    {
        std::size_t regions = 0;
        std::size_t assignedEntities = 0;
        std::size_t unassignedEntities = 0;
        std::uint64_t synchronizationCount = 0;
        std::uint64_t assignmentCount = 0;
        std::uint64_t migrationCount = 0;
        std::uint64_t removalCount = 0;
    };

    struct WorldEntityPartitionedEvent
    {
        EntityHandle entity{};
        WorldRegionKey region{};
    };

    struct WorldEntityPartitionChangedEvent
    {
        EntityHandle entity{};
        WorldRegionKey previous{};
        WorldRegionKey current{};
    };

    struct WorldEntityUnpartitionedEvent
    {
        EntityHandle entity{};
        WorldRegionKey previous{};
    };

    // Maintains a real spatial index over the live ECS World. It does not own
    // entities or duplicate their components: the World remains authoritative.
    // Call Synchronize on the world-owning thread after movement/system updates.
    class WorldPartitioningSystem final
    {
    public:
        explicit WorldPartitioningSystem(WorldPartitionConfig config = {})
            : m_config(config)
        {
            ValidateConfig();
        }

        WorldPartitioningSystem(const WorldPartitioningSystem&) = delete;
        WorldPartitioningSystem& operator=(const WorldPartitioningSystem&) = delete;

        [[nodiscard]] const WorldPartitionConfig& Config() const noexcept { return m_config; }

        [[nodiscard]] SystemToken RegisterWith(SystemScheduler& scheduler, int priority = -900)
        {
            return scheduler.RegisterSystem("WorldPartitioningSystem", priority,
                [this](World& world, float)
                {
                    std::string error;
                    if (!Synchronize(world, &error))
                        throw std::runtime_error(error);
                });
        }

        [[nodiscard]] bool Synchronize(World& world, std::string* error = nullptr)
        {
            m_lastError.clear();
            if (m_worldId != 0 && m_worldId != world.GetWorldId())
                return Fail(error, "Partition index belongs to another World; call Reset before reuse.");

            std::map<WorldRegionKey, std::set<EntityId>> nextRegions;
            std::map<EntityId, WorldRegionKey> nextMembership;
            std::map<EntityId, EntityHandle> nextHandles;
            std::size_t unassigned = 0;

            for (const Entity& entity : world.GetEntities())
            {
                const TransformComponent* transform = world.GetComponent<TransformComponent>(entity.id);
                if (!transform)
                {
                    ++unassigned;
                    continue;
                }

                WorldRegionKey key;
                if (!ToRegion(transform->position[0], transform->position[2], key))
                    return Fail(error, "Entity transform is non-finite or outside the supported region coordinate range.");

                nextRegions[key].insert(entity.id);
                nextMembership.emplace(entity.id, key);
                nextHandles.emplace(entity.id, world.GetHandle(entity.id));
            }

            for (const auto& [id, previous] : m_membership)
            {
                const auto current = nextMembership.find(id);
                const auto handle = m_handles.find(id);
                if (current == nextMembership.end())
                {
                    if (handle != m_handles.end())
                    {
                        world.PublishEvent(WorldEntityUnpartitionedEvent{handle->second, previous});
                        ++m_removalCount;
                    }
                }
                else if (current->second != previous)
                {
                    world.PublishEvent(WorldEntityPartitionChangedEvent{
                        nextHandles.at(id), previous, current->second});
                    ++m_migrationCount;
                }
            }

            for (const auto& [id, current] : nextMembership)
            {
                if (m_membership.find(id) == m_membership.end())
                {
                    world.PublishEvent(WorldEntityPartitionedEvent{nextHandles.at(id), current});
                    ++m_assignmentCount;
                }
            }

            m_worldId = world.GetWorldId();
            m_regions.swap(nextRegions);
            m_membership.swap(nextMembership);
            m_handles.swap(nextHandles);
            m_unassignedEntities = unassigned;
            ++m_synchronizationCount;
            if (error) error->clear();
            return true;
        }

        // Explicitly removes one entity from the index. Synchronize will also
        // discover removals automatically, but this is useful for destruction hooks.
        [[nodiscard]] bool RemoveEntity(World& world, EntityId id)
        {
            if (m_worldId != 0 && m_worldId != world.GetWorldId()) return false;
            const auto found = m_membership.find(id);
            if (found == m_membership.end()) return false;
            const auto handle = m_handles.find(id);
            if (handle != m_handles.end())
                world.PublishEvent(WorldEntityUnpartitionedEvent{handle->second, found->second});
            auto region = m_regions.find(found->second);
            if (region != m_regions.end())
            {
                region->second.erase(id);
                if (region->second.empty()) m_regions.erase(region);
            }
            m_membership.erase(found);
            m_handles.erase(id);
            ++m_removalCount;
            return true;
        }

        void Reset() noexcept
        {
            m_worldId = 0;
            m_regions.clear();
            m_membership.clear();
            m_handles.clear();
            m_unassignedEntities = 0;
            m_synchronizationCount = 0;
            m_assignmentCount = 0;
            m_migrationCount = 0;
            m_removalCount = 0;
            m_lastError.clear();
        }

        [[nodiscard]] bool ToRegion(double x, double z, WorldRegionKey& result) const noexcept
        {
            if (!std::isfinite(x) || !std::isfinite(z)) return false;
            const double rx = std::floor((x - m_config.originX) / m_config.regionSize);
            const double rz = std::floor((z - m_config.originZ) / m_config.regionSize);
            if (rx < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
                rx > static_cast<double>(std::numeric_limits<std::int32_t>::max()) ||
                rz < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
                rz > static_cast<double>(std::numeric_limits<std::int32_t>::max()))
                return false;
            result = {static_cast<std::int32_t>(rx), static_cast<std::int32_t>(rz)};
            return true;
        }

        [[nodiscard]] bool GetRegionBounds(WorldRegionKey key, WorldPartitionAabb& bounds) const noexcept
        {
            const double minX = m_config.originX + static_cast<double>(key.x) * m_config.regionSize;
            const double minZ = m_config.originZ + static_cast<double>(key.z) * m_config.regionSize;
            const double maxX = minX + m_config.regionSize;
            const double maxZ = minZ + m_config.regionSize;
            if (!std::isfinite(minX) || !std::isfinite(minZ) ||
                !std::isfinite(maxX) || !std::isfinite(maxZ)) return false;
            bounds = {minX, minZ, maxX, maxZ};
            return true;
        }

        [[nodiscard]] bool FindRegion(EntityId id, WorldRegionKey& key) const noexcept
        {
            const auto found = m_membership.find(id);
            if (found == m_membership.end()) return false;
            key = found->second;
            return true;
        }

        [[nodiscard]] std::vector<EntityHandle> GetRegionEntities(WorldRegionKey key) const
        {
            std::vector<EntityHandle> result;
            const auto found = m_regions.find(key);
            if (found == m_regions.end()) return result;
            result.reserve(found->second.size());
            for (const EntityId id : found->second)
            {
                const auto handle = m_handles.find(id);
                if (handle != m_handles.end()) result.push_back(handle->second);
            }
            return result;
        }

        // Returns candidate regions whose half-open bounds intersect the query.
        [[nodiscard]] std::vector<WorldRegionKey> QueryRegions(const WorldPartitionAabb& area) const
        {
            std::vector<WorldRegionKey> result;
            if (!area.IsValid()) return result;
            for (const auto& [key, ids] : m_regions)
            {
                (void)ids;
                WorldPartitionAabb bounds;
                if (!GetRegionBounds(key, bounds)) continue;
                if (bounds.minX <= area.maxX && bounds.maxX > area.minX &&
                    bounds.minZ <= area.maxZ && bounds.maxZ > area.minZ)
                    result.push_back(key);
            }
            return result;
        }

        // Exact entity query: region candidates are broad-phase filtered, then
        // current world transforms are checked to avoid returning false positives.
        [[nodiscard]] std::vector<EntityHandle> QueryEntities(
            const World& world, const WorldPartitionAabb& area) const
        {
            std::vector<EntityHandle> result;
            if (!area.IsValid() || (m_worldId != 0 && m_worldId != world.GetWorldId()))
                return result;
            for (const WorldRegionKey key : QueryRegions(area))
            {
                const auto region = m_regions.find(key);
                if (region == m_regions.end()) continue;
                for (const EntityId id : region->second)
                {
                    const auto* transform = world.GetComponent<TransformComponent>(id);
                    const auto handle = m_handles.find(id);
                    if (!transform || handle == m_handles.end() || !world.IsAlive(handle->second))
                        continue;
                    const double x = transform->position[0];
                    const double z = transform->position[2];
                    if (x >= area.minX && x <= area.maxX &&
                        z >= area.minZ && z <= area.maxZ)
                        result.push_back(handle->second);
                }
            }
            return result;
        }

        [[nodiscard]] std::vector<WorldRegionKey> GetNeighbors(WorldRegionKey key,
            bool includeDiagonals = true) const
        {
            std::vector<WorldRegionKey> result;
            const int first = includeDiagonals ? -1 : 0;
            const int last = includeDiagonals ? 1 : 0;
            for (int z = first; z <= last; ++z)
                for (int x = first; x <= last; ++x)
                {
                    if (x == 0 && z == 0) continue;
                    const auto nx = static_cast<std::int64_t>(key.x) + x;
                    const auto nz = static_cast<std::int64_t>(key.z) + z;
                    if (nx < std::numeric_limits<std::int32_t>::min() ||
                        nx > std::numeric_limits<std::int32_t>::max() ||
                        nz < std::numeric_limits<std::int32_t>::min() ||
                        nz > std::numeric_limits<std::int32_t>::max()) continue;
                    result.push_back({static_cast<std::int32_t>(nx), static_cast<std::int32_t>(nz)});
                }
            return result;
        }

        [[nodiscard]] WorldPartitionStats Stats() const noexcept
        {
            WorldPartitionStats result;
            result.regions = m_regions.size();
            result.assignedEntities = m_membership.size();
            result.unassignedEntities = m_unassignedEntities;
            result.synchronizationCount = m_synchronizationCount;
            result.assignmentCount = m_assignmentCount;
            result.migrationCount = m_migrationCount;
            result.removalCount = m_removalCount;
            return result;
        }

        [[nodiscard]] bool Validate(const World& world, std::string* error = nullptr) const
        {
            if (m_worldId != 0 && m_worldId != world.GetWorldId())
                return Fail(error, "Partition index belongs to another World.");
            std::size_t indexed = 0;
            for (const auto& [key, ids] : m_regions)
            {
                for (const EntityId id : ids)
                {
                    ++indexed;
                    const auto membership = m_membership.find(id);
                    const auto handle = m_handles.find(id);
                    const auto* transform = world.GetComponent<TransformComponent>(id);
                    WorldRegionKey actual;
                    if (membership == m_membership.end() || membership->second != key ||
                        handle == m_handles.end() || !world.IsAlive(handle->second) ||
                        !transform || !ToRegion(transform->position[0], transform->position[2], actual) ||
                        actual != key)
                        return Fail(error, "Partition index invariant failed for an indexed entity.");
                }
            }
            std::size_t spatialEntities = 0;
            std::size_t nonSpatialEntities = 0;
            for (const Entity& entity : world.GetEntities())
            {
                const auto* transform = world.GetComponent<TransformComponent>(entity.id);
                if (!transform)
                {
                    ++nonSpatialEntities;
                    continue;
                }
                ++spatialEntities;
                WorldRegionKey expected;
                const auto membership = m_membership.find(entity.id);
                if (!ToRegion(transform->position[0], transform->position[2], expected) ||
                    membership == m_membership.end() || membership->second != expected)
                    return Fail(error, "A spatial ECS entity is missing or stale in the partition index.");
            }
            if (indexed != m_membership.size() || m_membership.size() != m_handles.size() ||
                spatialEntities != m_membership.size() || nonSpatialEntities != m_unassignedEntities)
                return Fail(error, "Partition membership, region, or unassigned entity counts are inconsistent.");
            if (error) error->clear();
            return true;
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        WorldPartitionConfig m_config;
        std::uint64_t m_worldId = 0;
        std::map<WorldRegionKey, std::set<EntityId>> m_regions;
        std::map<EntityId, WorldRegionKey> m_membership;
        std::map<EntityId, EntityHandle> m_handles;
        std::size_t m_unassignedEntities = 0;
        std::uint64_t m_synchronizationCount = 0;
        std::uint64_t m_assignmentCount = 0;
        std::uint64_t m_migrationCount = 0;
        std::uint64_t m_removalCount = 0;
        mutable std::string m_lastError;

        void ValidateConfig()
        {
            if (!std::isfinite(m_config.regionSize) || m_config.regionSize <= 0.0 ||
                !std::isfinite(m_config.originX) || !std::isfinite(m_config.originZ))
                throw std::invalid_argument("World partition region size and origin must be finite; size must be positive.");
        }

        bool Fail(std::string* output, std::string message) const
        {
            m_lastError = std::move(message);
            if (output) *output = m_lastError;
            return false;
        }
    };
}
