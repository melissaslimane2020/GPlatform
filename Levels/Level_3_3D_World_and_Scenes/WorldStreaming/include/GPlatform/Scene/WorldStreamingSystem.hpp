#pragma once

#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "GPlatform/Scene/WorldRegionKey.hpp"
#include "GPlatform/Scene/WorldSpatialIndex.hpp"

#include <algorithm>
#include <atomic>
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
        // A non-zero byte budget requires a conservative per-region upper-bound estimator.
        std::size_t maxResidentBytes = 0;
        // Bounds the aggregate in-memory copies held by asynchronous save jobs.
        std::size_t maxConcurrentSaves = 2;
        std::size_t maxSaveSnapshotBytes = 0;
        std::function<std::size_t(WorldRegionKey)> estimateRegionBytes;
    };

    struct WorldStreamingStats
    {
        std::size_t residentRegions = 0;
        std::size_t loadingRegions = 0;
        std::size_t savingRegions = 0;
        std::size_t loadedEntities = 0;
        std::size_t loadFailures = 0;
        std::size_t saveFailures = 0;
        std::size_t cancelledLoads = 0;
        std::size_t staleSaveResults = 0;
        std::size_t memoryBudgetDeferrals = 0;
        std::size_t residentBytes = 0;
        std::size_t reservedBytes = 0;
        std::size_t savingSnapshotBytes = 0;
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
        using CancellableLoadRegion = std::function<bool(
            WorldRegionKey, World&, const std::atomic_bool&, std::string&)>;
        using SaveRegion = std::function<bool(WorldRegionKey, const World&, std::string&)>;
        using FocusProvider = std::function<std::array<float, 3>(const World&)>;

        WorldStreamingSystem(LoadRegion loader, SaveRegion saver,
            WorldStreamingConfig config = {})
            : WorldStreamingSystem(AdaptLoader(std::move(loader)), std::move(saver), std::move(config))
        {
        }

        WorldStreamingSystem(CancellableLoadRegion loader, SaveRegion saver,
            WorldStreamingConfig config = {})
            : m_loader(std::move(loader)), m_saver(std::move(saver)), m_config(std::move(config)),
              m_spatialIndex(WorldSpatialIndexConfig{static_cast<double>(m_config.regionSize), 4096, 65536})
        {
            ValidateConfig();
        }

        WorldStreamingSystem(const WorldStreamingSystem&) = delete;
        WorldStreamingSystem& operator=(const WorldStreamingSystem&) = delete;

        ~WorldStreamingSystem()
        {
            CancelAllLoads();
            WaitForIo();
        }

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
            {
                CancelAllLoads();
                return Fail(error, "Streaming focus must contain finite X/Z coordinates.");
            }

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

            // A request that is no longer in the desired window is cancelled. Legacy
            // providers cannot stop work cooperatively, but their results are still discarded.
            for (auto& [key, region] : m_regions)
            {
                const bool wanted = ContainsRegion(desired, key);
                if ((wanted && !region.wasDesired) || (!wanted && region.wasDesired))
                {
                    region.loadRetryBlocked = false;
                    region.saveRetryBlocked = false;
                }
                region.wasDesired = wanted;
                if (!wanted && region.loading && region.cancellation)
                    region.cancellation->store(true, std::memory_order_release);
            }

            PollLoads(world);
            std::size_t started = 0;
            std::size_t inFlight = CountLoading();
            std::size_t resident = CountResident();
            for (const WorldRegionKey key : desired)
            {
                if (started >= m_config.maxLoadsPerUpdate ||
                    inFlight >= m_config.maxConcurrentLoads ||
                    resident + inFlight >= m_config.maxResidentRegions) break;
                auto& region = m_regions[key];
                region.wasDesired = true;
                if (region.resident || region.loading || region.saving || region.loadRetryBlocked) continue;
                const std::size_t estimate = EstimateBytes(key);
                const std::size_t residentBytes = ResidentBytes();
                const std::size_t reservedBytes = ReservedBytes();
                if (m_config.maxResidentBytes != 0 &&
                    (estimate > m_config.maxResidentBytes ||
                     residentBytes > m_config.maxResidentBytes - estimate ||
                     reservedBytes > m_config.maxResidentBytes - estimate - residentBytes))
                {
                    ++m_memoryBudgetDeferrals;
                    continue;
                }
                StartLoad(key, region, estimate, world);
                ++started;
                ++inFlight;
            }

            for (auto& [key, region] : m_regions)
            {
                if (!region.resident || region.loading || region.saving || region.saveRetryBlocked) continue;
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
            result.cancelledLoads = m_cancelledLoads;
            result.staleSaveResults = m_staleSaveResults;
            result.memoryBudgetDeferrals = m_memoryBudgetDeferrals;
            result.residentBytes = ResidentBytes();
            result.reservedBytes = ReservedBytes();
            result.savingSnapshotBytes = SavingSnapshotBytes();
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

        // Visibility and other CPU consumers query the same index that tracks
        // resident streaming regions. Bounds are world-space AABBs.
        [[nodiscard]] std::vector<WorldRegionKey> QueryResidentRegions(
            const WorldSpatialBounds& bounds) const
        {
            std::vector<WorldRegionKey> result;
            for (const auto& entry : m_spatialIndex.Query(bounds))
                result.push_back(entry.region);
            return result;
        }

        [[nodiscard]] const WorldSpatialIndex& SpatialIndex() const noexcept
        {
            return m_spatialIndex;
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
            bool wasDesired = false;
            bool loadRetryBlocked = false;
            bool saveRetryBlocked = false;
            std::vector<EntityHandle> entities;
            std::shared_ptr<std::atomic_bool> cancellation;
            std::size_t estimatedBytes = 0;
            std::size_t reservedBytes = 0;
            std::size_t snapshotBytes = 0;
            std::uint64_t saveCursor = 0;
            std::future<LoadResult> load;
            std::future<bool> save;
            std::shared_ptr<World> saveSnapshot;
            std::string error;
        };

        CancellableLoadRegion m_loader;
        SaveRegion m_saver;
        WorldStreamingConfig m_config;
        std::map<WorldRegionKey, RegionState> m_regions;
        WorldSpatialIndex m_spatialIndex;
        std::size_t m_loadFailures = 0;
        std::size_t m_saveFailures = 0;
        std::size_t m_cancelledLoads = 0;
        std::size_t m_staleSaveResults = 0;
        std::size_t m_memoryBudgetDeferrals = 0;
        std::string m_lastError;

        static CancellableLoadRegion AdaptLoader(LoadRegion loader)
        {
            if (!loader) throw std::invalid_argument("World streaming requires a load provider.");
            return [loader = std::move(loader)](WorldRegionKey key, World& payload,
                const std::atomic_bool& cancelled, std::string& error)
            {
                if (cancelled.load(std::memory_order_acquire)) return false;
                return loader(key, payload, error);
            };
        }

        void ValidateConfig()
        {
            if (!m_loader || !m_saver)
                throw std::invalid_argument("World streaming requires both load and save providers.");
            if (!std::isfinite(m_config.regionSize) || m_config.regionSize <= 0.0f ||
                m_config.loadRadius < 0 || m_config.loadRadius > 1024 ||
                m_config.unloadRadius < m_config.loadRadius || m_config.unloadRadius > 2048 ||
                m_config.maxConcurrentLoads == 0 || m_config.maxLoadsPerUpdate == 0 ||
                m_config.maxResidentRegions == 0 || m_config.maxConcurrentSaves == 0 ||
                ((m_config.maxResidentBytes != 0 || m_config.maxSaveSnapshotBytes != 0) &&
                 !m_config.estimateRegionBytes))
                throw std::invalid_argument("Invalid world streaming configuration.");
        }

        [[nodiscard]] WorldRegionKey ToRegion(float x, float z) const noexcept
        {
            return {static_cast<std::int32_t>(std::floor(x / m_config.regionSize)),
                    static_cast<std::int32_t>(std::floor(z / m_config.regionSize))};
        }

        void StartLoad(WorldRegionKey key, RegionState& region, std::size_t estimate, World& world)
        {
            const auto loader = m_loader;
            auto cancellation = std::make_shared<std::atomic_bool>(false);
            region.loading = true;
            region.cancellation = cancellation;
            region.reservedBytes = estimate;
            region.error.clear();
            try
            {
                region.load = std::async(std::launch::async, [loader, key, cancellation]()
                {
                    LoadResult result;
                    try { result.success = loader(key, result.payload, *cancellation, result.error); }
                    catch (const std::exception& e) { result.error = e.what(); }
                    catch (...) { result.error = "Unknown exception in region loader."; }
                    if (!result.success && result.error.empty())
                        result.error = "Region loader rejected the request.";
                    return result;
                });
            }
            catch (const std::exception& e)
            {
                region.loading = false;
                region.cancellation.reset();
                region.reservedBytes = 0;
                region.loadRetryBlocked = true;
                region.error = std::string("Could not launch region load: ") + e.what();
                m_lastError = region.error;
                ++m_loadFailures;
                world.PublishEvent(WorldRegionStreamingFailedEvent{key, true, region.error});
            }
        }

        void StartSave(WorldRegionKey key, RegionState& region, World& world)
        {
            if (CountSaving() >= m_config.maxConcurrentSaves) return;
            const std::size_t snapshotEstimate = region.estimatedBytes;
            const std::size_t activeSnapshotBytes = SavingSnapshotBytes();
            if (m_config.maxSaveSnapshotBytes != 0 &&
                (snapshotEstimate > m_config.maxSaveSnapshotBytes ||
                 activeSnapshotBytes > m_config.maxSaveSnapshotBytes - snapshotEstimate))
            {
                ++m_memoryBudgetDeferrals;
                return;
            }
            auto snapshot = std::make_shared<World>();
            std::vector<EntityHandle> handles;
            const std::uint64_t saveCursor = world.GetChangeCursor();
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
                    region.saveRetryBlocked = true;
                    region.error = "A region entity contains a component that cannot be copied.";
                    m_lastError = region.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, false, region.error});
                    return;
                }
                handles.push_back(world.GetHandle(entity.id));
            }
            for (const EntityHandle handle : handles)
            {
                const EntityId parent = world.GetParent(handle.id);
                if (parent != 0 && snapshot->FindEntity(parent))
                    (void)snapshot->SetParent(handle.id, parent);
            }

            region.saving = true;
            region.snapshotBytes = snapshotEstimate;
            region.saveCursor = saveCursor;
            region.saveSnapshot = snapshot;
            try
            {
                region.save = std::async(std::launch::async, [saver = m_saver, key, snapshot]()
                {
                    std::string reason;
                    try { return saver(key, *snapshot, reason); }
                    catch (...) { return false; }
                });
                region.entities = std::move(handles);
            }
            catch (const std::exception& e)
            {
                region.saving = false;
                region.snapshotBytes = 0;
                region.saveSnapshot.reset();
                region.saveRetryBlocked = true;
                region.error = std::string("Could not launch region save: ") + e.what();
                m_lastError = region.error;
                ++m_saveFailures;
                world.PublishEvent(WorldRegionStreamingFailedEvent{key, false, region.error});
            }
        }

        void PollLoads(World& world)
        {
            for (auto& [key, region] : m_regions)
            {
                if (!region.loading ||
                    region.load.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
                LoadResult result = region.load.get();
                region.loading = false;
                const std::size_t completedEstimate = region.reservedBytes;
                const bool cancelled = region.cancellation &&
                    region.cancellation->load(std::memory_order_acquire);
                region.cancellation.reset();
                region.reservedBytes = 0;
                if (cancelled)
                {
                    ++m_cancelledLoads;
                    continue;
                }
                if (!result.success)
                {
                    ++m_loadFailures;
                    region.loadRetryBlocked = true;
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
                    region.loadRetryBlocked = true;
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
                region.entities.clear();
                region.entities.reserve(restored.size());
                for (const EntityId id : restored) region.entities.push_back(world.GetHandle(id));
                if (!IndexResidentRegion(key))
                {
                    for (const EntityId id : restored) (void)world.DestroyEntity(id);
                    region.entities.clear();
                    ++m_loadFailures;
                    region.loadRetryBlocked = true;
                    m_lastError = "Could not publish resident region bounds to the world spatial index.";
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, true, m_lastError});
                    continue;
                }
                region.resident = true;
                region.loadRetryBlocked = false;
                region.estimatedBytes = completedEstimate;
                region.reservedBytes = 0;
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
                region.snapshotBytes = 0;
                region.saveSnapshot.reset();
                if (!saved)
                {
                    ++m_saveFailures;
                    region.saveRetryBlocked = true;
                    region.error = "Region persistence provider failed; live entities were retained.";
                    m_lastError = region.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, false, region.error});
                    continue;
                }

                // A successful asynchronous write is not permission to delete a newer
                // live version. The bounded World journal makes this fail-safe: if the
                // journal rolled over, or any saved entity changed/recycled, keep it live.
                const WorldChangeBatch changes = world.ReadChangesSince(region.saveCursor);
                bool stale = !changes.complete;
                for (const auto& change : changes.changes)
                {
                    if (std::find(region.entities.begin(), region.entities.end(), change.entity)
                            != region.entities.end() ||
                        EntityBelongsToRegion(world, change.entity.id, key))
                    {
                        stale = true;
                        break;
                    }
                }
                for (const EntityHandle handle : region.entities)
                    if (!world.IsAlive(handle)) { stale = true; break; }

                if (stale)
                {
                    ++m_staleSaveResults;
                    region.saveRetryBlocked = true;
                    region.error = "Region changed while persistence was in flight; live entities were retained for a fresh save.";
                    m_lastError = region.error;
                    world.PublishEvent(WorldRegionStreamingFailedEvent{key, false, region.error});
                    continue;
                }

                for (const EntityHandle handle : region.entities)
                    (void)world.DestroyEntity(handle);
                const auto count = region.entities.size();
                region.entities.clear();
                region.estimatedBytes = 0;
                region.saveRetryBlocked = false;
                region.resident = false;
                (void)m_spatialIndex.Remove(SpatialId(key));
                world.PublishEvent(WorldRegionUnloadedEvent{key, count});
            }
        }

        static std::uint64_t SpatialId(WorldRegionKey key) noexcept
        {
            return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.x)) << 32) |
                static_cast<std::uint32_t>(key.z);
        }

        bool IndexResidentRegion(WorldRegionKey key)
        {
            const double minX = static_cast<double>(key.x) * m_config.regionSize;
            const double minZ = static_cast<double>(key.z) * m_config.regionSize;
            const double maxX = minX + m_config.regionSize;
            const double maxZ = minZ + m_config.regionSize;
            const WorldSpatialBounds bounds{
                {{minX, (std::numeric_limits<double>::lowest)(), minZ}},
                {{maxX, (std::numeric_limits<double>::max)(), maxZ}}
            };
            return m_spatialIndex.Upsert(SpatialId(key), key, bounds);
        }

        bool EntityBelongsToRegion(const World& world, EntityId id, WorldRegionKey key) const noexcept
        {
            const auto* transform = world.GetComponent<TransformComponent>(id);
            if (!transform || !std::isfinite(transform->position[0]) ||
                !std::isfinite(transform->position[2])) return false;
            const double x = std::floor(static_cast<double>(transform->position[0]) / m_config.regionSize);
            const double z = std::floor(static_cast<double>(transform->position[2]) / m_config.regionSize);
            return x >= std::numeric_limits<std::int32_t>::min() &&
                x <= std::numeric_limits<std::int32_t>::max() &&
                z >= std::numeric_limits<std::int32_t>::min() &&
                z <= std::numeric_limits<std::int32_t>::max() &&
                WorldRegionKey{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)} == key;
        }

        void CancelAllLoads() noexcept
        {
            for (auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.loading && region.cancellation)
                    region.cancellation->store(true, std::memory_order_release);
            }
        }

        static bool ContainsRegion(const std::vector<WorldRegionKey>& regions, WorldRegionKey key)
        {
            return std::find(regions.begin(), regions.end(), key) != regions.end();
        }

        std::size_t EstimateBytes(WorldRegionKey key) const
        {
            if (m_config.maxResidentBytes == 0 && m_config.maxSaveSnapshotBytes == 0) return 0;
            try { return m_config.estimateRegionBytes(key); }
            catch (...) { return (std::numeric_limits<std::size_t>::max)(); }
        }

        std::size_t ResidentBytes() const noexcept
        {
            std::size_t total = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.resident)
                {
                    if (region.estimatedBytes > (std::numeric_limits<std::size_t>::max)() - total)
                        return (std::numeric_limits<std::size_t>::max)();
                    total += region.estimatedBytes;
                }
            }
            return total;
        }

        std::size_t ReservedBytes() const noexcept
        {
            std::size_t total = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.loading)
                {
                    if (region.reservedBytes > (std::numeric_limits<std::size_t>::max)() - total)
                        return (std::numeric_limits<std::size_t>::max)();
                    total += region.reservedBytes;
                }
            }
            return total;
        }

        std::size_t CountSaving() const noexcept
        {
            std::size_t count = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.saving) ++count;
            }
            return count;
        }

        std::size_t SavingSnapshotBytes() const noexcept
        {
            std::size_t total = 0;
            for (const auto& [key, region] : m_regions)
            {
                (void)key;
                if (region.saving)
                {
                    if (region.snapshotBytes > (std::numeric_limits<std::size_t>::max)() - total)
                        return (std::numeric_limits<std::size_t>::max)();
                    total += region.snapshotBytes;
                }
            }
            return total;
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
