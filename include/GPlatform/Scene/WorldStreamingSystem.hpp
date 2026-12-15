#pragma once

#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/WorldRegionKey.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct WorldStreamingConfig
    {
        float regionSize = 128.0f;
        std::int32_t loadRadius = 2;
        std::int32_t unloadRadius = 3;
        std::size_t maxConcurrentLoads = 2;
        std::size_t maxLoadsPerUpdate = 2;
        std::size_t maxResidentRegions = 32;
    };

    struct WorldStreamingStats
    {
        std::size_t residentRegions = 0;
        std::size_t loadingRegions = 0;
        std::size_t savingRegions = 0;
        std::size_t loadedEntities = 0;
        std::size_t loadFailures = 0;
        std::size_t saveFailures = 0;
    };

    struct WorldRegionLoadedEvent { WorldRegionKey region; std::size_t entities = 0; };
    struct WorldRegionUnloadedEvent { WorldRegionKey region; std::size_t entities = 0; };
    struct WorldRegionStreamingFailedEvent { WorldRegionKey region; bool loading = true; std::string reason; };

    // Streams region payloads on worker threads and commits ECS mutations only
    // from Update(), so the live World is never concurrently modified by I/O jobs.
    // The provider owns the actual region format (scene serialization, asset bundles,
    // or remote data); failed saves never remove entities from the live world.
    class WorldStreamingSystem final
    {
    public:
        using LoadRegion = std::function<bool(WorldRegionKey, World&, std::string&)>;
        using SaveRegion = std::function<bool(WorldRegionKey, const World&, std::string&)>;
        using FocusProvider = std::function<std::array<float, 3>(const World&)>;

        WorldStreamingSystem(LoadRegion loader, SaveRegion saver,
            WorldStreamingConfig config = {})
            : m_loader(std::move(loader)), m_saver(std::move(saver)), m_config(config)
        {
            ValidateConfig();
        }

        WorldStreamingSystem(const WorldStreamingSystem&) = delete;
        WorldStreamingSystem& operator=(const WorldStreamingSystem&) = delete;

        // Call once per frame with the world-space focus position (usually the
        // player/camera). Region coordinates use floor(), including negatives.
        [[nodiscard]] SystemToken RegisterWith(SystemScheduler& scheduler,
            FocusProvider focusProvider, int priority = -1000)
        {
            if (!focusProvider)
                throw std::invalid_argument("World streaming requires a focus provider.");
            return scheduler.RegisterSystem("WorldStreamingSystem", priority,
                [this, focusProvider = std::move(focusProvider)](World& world, float)
                {
                    const auto focus = focusProvider(world);
                    std::string error;
                    (void)Update(world, focus.data(), &error);
                });
        }

        [[nodiscard]] bool Update(World& world, const float focus[3], std::string* error = nullptr)
        {
            m_lastError.clear();
            if (!focus || !std::isfinite(focus[0]) || !std::isfinite(focus[2]))
                return Fail(error, "Streaming focus must contain finite X/Z coordinates.");

            PollLoads(world);
            PollSaves(world);

            const double regionX = std::floor(static_cast<double>(focus[0]) / m_config.regionSize);
            const double regionZ = std::floor(static_cast<double>(focus[2]) / m_config.regionSize);
            const double minRegion = static_cast<double>(std::numeric_limits<std::int32_t>::min()) + m_config.loadRadius;
            const double maxRegion = static_cast<double>(std::numeric_limits<std::int32_t>::max()) - m_config.loadRadius;
            if (regionX < minRegion || regionX > maxRegion || regionZ < minRegion || regionZ > maxRegion)
                return Fail(error, "Streaming focus is outside the supported region coordinate range.");
            const WorldRegionKey center{static_cast<std::int32_t>(regionX), static_cast<std::int32_t>(regionZ)};
            std::vector<WorldRegionKey> desired;
            desired.reserve(static_cast<std::size_t>(m_config.loadRadius * 2 + 1) *
                static_cast<std::size_t>(m_config.loadRadius * 2 + 1));
            for (std::int32_t z = -m_config.loadRadius; z <= m_config.loadRadius; ++z)
                for (std::int32_t x = -m_config.loadRadius; x <= m_config.loadRadius; ++x)
                    desired.push_back({center.x + x, center.z + z});
            std::sort(desired.begin(), desired.end(), [center](WorldRegionKey a, WorldRegionKey b)
            {
                const auto distanceA = (a.x - center.x) * (a.x - center.x) +
                    (a.z - center.z) * (a.z - center.z);
                const auto distanceB = (b.x - center.x) * (b.x - center.x) +
                    (b.z - center.z) * (b.z - center.z);
                return distanceA == distanceB ? a < b : distanceA < distanceB;
            });

            std::size_t started = 0;
            std::size_t inFlight = CountLoading();
            std::size_t resident = CountResident();
            for (const WorldRegionKey key : desired)
            {
                if (started >= m_config.maxLoadsPerUpdate ||
                    inFlight >= m_config.maxConcurrentLoads ||
                    resident + inFlight >= m_config.maxResidentRegions) break;
                auto& region = m_regions[key];
                if (region.resident || region.loading || region.saving) continue;
                StartLoad(key, region);
                ++started;
                ++inFlight;
            }

            for (auto& [key, region] : m_regions)
            {
                if (!region.resident || region.loading || region.saving) continue;
                const auto dx = std::abs(static_cast<std::int64_t>(key.x) - center.x);
                const auto dz = std::abs(static_cast<std::int64_t>(key.z) - center.z);
                if (std::max(dx, dz) > m_config.unloadRadius)
                    StartSave(key, region, world);
            }

            PollLoads(world);
            PollSaves(world);
            if (error) *error = m_lastError;
            return m_lastError.empty();
        }

        [[nodiscard]] WorldStreamingStats Stats() const noexcept
        {
            WorldStreamingStats result;
            result.loadFailures = m_loadFailures;
            result.saveFailures = m_saveFailures;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                result.residentRegions += region.resident ? 1u : 0u;
                result.loadingRegions += region.loading ? 1u : 0u;
                result.savingRegions += region.saving ? 1u : 0u;
                if (region.resident) result.loadedEntities += region.entities.size();
            }
            return result;
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }
        [[nodiscard]] bool IsResident(WorldRegionKey key) const noexcept
        {
            const auto found = m_regions.find(key);
            return found != m_regions.end() && found->second.resident;
        }

        // Waits for outstanding provider operations. It does not mutate the World;
        // call Update() afterwards to commit completed jobs on the owning thread.
        void WaitForIo()
        {
            for (auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.loading) region.load.wait();
                if (region.saving) region.save.wait();
            }
        }

    private:
        struct LoadResult
        {
            World payload;
            bool success = false;
            std::string error;
        };
        struct RegionState
        {
            bool resident = false;
            bool loading = false;
            bool saving = false;
            std::vector<EntityId> entities;
            std::future<LoadResult> load;
            std::future<bool> save;
            std::shared_ptr<World> saveSnapshot;
            std::string error;
        };

        LoadRegion m_loader;
        SaveRegion m_saver;
        WorldStreamingConfig m_config;
        std::map<WorldRegionKey, RegionState> m_regions;
        std::size_t m_loadFailures = 0;
        std::size_t m_saveFailures = 0;
        std::string m_lastError;

        void ValidateConfig()
        {
            if (!m_loader || !m_saver)
                throw std::invalid_argument("World streaming requires both load and save providers.");
            if (!std::isfinite(m_config.regionSize) || m_config.regionSize <= 0.0f ||
                m_config.loadRadius < 0 || m_config.loadRadius > 1024 ||
                m_config.unloadRadius < m_config.loadRadius || m_config.unloadRadius > 2048 ||
                m_config.maxConcurrentLoads == 0 || m_config.maxLoadsPerUpdate == 0 ||
                m_config.maxResidentRegions == 0)
                throw std::invalid_argument("Invalid world streaming configuration.");
        }

        [[nodiscard]] WorldRegionKey ToRegion(float x, float z) const noexcept
        {
            return {static_cast<std::int32_t>(std::floor(x / m_config.regionSize)),
                    static_cast<std::int32_t>(std::floor(z / m_config.regionSize))};
        }

        void StartLoad(WorldRegionKey key, RegionState& region)
        {
            const auto loader = m_loader;
            region.loading = true;
            region.error.clear();
            region.load = std::async(std::launch::async, [loader, key]()
            {
                LoadResult result;
                try { result.success = loader(key, result.payload, result.error); }
                catch (const std::exception& e) { result.error = e.what(); }
                catch (...) { result.error = "Unknown exception in region loader."; }
                if (!result.success && result.error.empty())
                    result.error = "Region loader rejected the request.";
                return result;
            });
        }

        void StartSave(WorldRegionKey key, RegionState& region, World& world)
        {
            auto snapshot = std::make_shared<World>();
            std::vector<EntityId> ids;
            for (const auto& entity : world.GetEntities())
            {
                const auto* transform = world.GetComponent<TransformComponent>(entity.id);
                if (!transform || !std::isfinite(transform->position[0]) ||
                    !std::isfinite(transform->position[2])) continue;
                const double regionX = std::floor(static_cast<double>(transform->position[0]) / m_config.regionSize);
                const double regionZ = std::floor(static_cast<double>(transform->position[2]) / m_config.regionSize);
                if (regionX < std::numeric_limits<std::int32_t>::min() ||
                    regionX > std::numeric_limits<std::int32_t>::max() ||
                    regionZ < std::numeric_limits<std::int32_t>::min() ||
                    regionZ > std::numeric_limits<std::int32_t>::max()) continue;
                if (WorldRegionKey{static_cast<std::int32_t>(regionX),
                    static_cast<std::int32_t>(regionZ)} != key) continue;
                const EntityId copyId = snapshot->CreateEntity(entity.name, entity.id);
                if (auto* copy = snapshot->FindEntity(copyId)) copy->enabled = entity.enabled;
                if (!world.CopyEntityComponentsTo(entity.id, *snapshot, copyId))
                {
                    ++m_saveFailures;
                    region.error = "A region entity contains a component that cannot be copied.";
                    m_lastError = region.error;
                    return;
                }
                ids.push_back(entity.id);
            }
            for (const EntityId id : ids)
            {
                const EntityId parent = world.GetParent(id);
                if (parent != 0 && snapshot->FindEntity(parent))
                    (void)snapshot->SetParent(id, parent);
            }

            region.saving = true;
            region.saveSnapshot = snapshot;
            region.save = std::async(std::launch::async, [saver = m_saver, key, snapshot]()
            {
                std::string reason;
                try { return saver(key, *snapshot, reason); }
                catch (...) { return false; }
            });
            region.entities = std::move(ids);
        }

        void PollLoads(World& world)
        {
            for (auto& [key, region] : m_regions)
            {
                if (!region.loading ||
                    region.load.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
                LoadResult result = region.load.get();
                region.loading = false;
                if (!result.success)
                {
                    ++m_loadFailures;
                    region.error = result.error;
                    m_lastError = result.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, true, result.error});
                    continue;
                }

                std::vector<EntityId> restored;
                bool valid = true;
                for (const auto& entity : result.payload.GetEntities())
                {
                    if (world.FindEntity(entity.id))
                    {
                        region.error = "Region load would duplicate a live entity ID.";
                        valid = false;
                        break;
                    }
                    const EntityId id = world.CreateEntity(entity.name, entity.id);
                    if (auto* target = world.FindEntity(id)) target->enabled = entity.enabled;
                    // Track the newly-created entity before copying components.
                    // CopyEntityComponentsTo can reject a non-copyable component;
                    // rollback must also destroy the entity whose copy just failed.
                    restored.push_back(id);
                    if (!result.payload.CopyEntityComponentsTo(entity.id, world, id))
                    {
                        region.error = "Region contains a component that cannot be copied.";
                        valid = false;
                        break;
                    }
                }
                if (!valid)
                {
                    for (const EntityId id : restored) (void)world.DestroyEntity(id);
                    ++m_loadFailures;
                    m_lastError = region.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, true, region.error});
                    continue;
                }
                for (const EntityId id : restored)
                {
                    const EntityId parent = result.payload.GetParent(id);
                    if (parent != 0 && world.FindEntity(parent))
                        (void)world.SetParent(id, parent);
                }
                region.entities = std::move(restored);
                region.resident = true;
                world.PublishEvent(WorldRegionLoadedEvent{key, region.entities.size()});
            }
        }

        void PollSaves(World& world)
        {
            for (auto& [key, region] : m_regions)
            {
                if (!region.saving ||
                    region.save.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
                const bool saved = region.save.get();
                region.saving = false;
                region.saveSnapshot.reset();
                if (!saved)
                {
                    ++m_saveFailures;
                    region.error = "Region persistence provider failed; live entities were retained.";
                    m_lastError = region.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, false, region.error});
                    continue;
                }
                for (const EntityId id : region.entities) (void)world.DestroyEntity(id);
                const auto count = region.entities.size();
                region.entities.clear();
                region.resident = false;
                world.PublishEvent(WorldRegionUnloadedEvent{key, count});
            }
        }

        std::size_t CountLoading() const noexcept
        {
            std::size_t count = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                count += region.loading ? 1u : 0u;
            }
            return count;
        }

        std::size_t CountResident() const noexcept
        {
            std::size_t count = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                count += region.resident ? 1u : 0u;
            }
            return count;
        }

        bool Fail(std::string* output, std::string message)
        {
            m_lastError = std::move(message);
            if (output) *output = m_lastError;
            return false;
        }
    };
}
