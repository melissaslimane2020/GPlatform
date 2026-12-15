#pragma once

#include "GPlatform/Scene/WorldResourceOwnership.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace GPlatform::Scene
{
    // Runtime isolation boundary: each live World receives a private resource
    // ownership registry. Resource names are therefore local to that world;
    // cross-world access is unavailable through this service.
    class WorldRuntimeIsolation final
    {
        struct Partition
        {
            std::unique_ptr<WorldResourceOwnership> resources;
        };

    public:
        class Scope final
        {
        public:
            Scope() = default;
            Scope(const Scope&) = delete;
            Scope& operator=(const Scope&) = delete;
            Scope(Scope&& other) noexcept : m_previous(other.m_previous), m_active(other.m_active)
            { other.m_active = false; }
            Scope& operator=(Scope&&) = delete;
            ~Scope() { Reset(); }

            void Reset() noexcept
            {
                if (!m_active) return;
                s_currentWorld = m_previous;
                m_active = false;
            }

        private:
            friend class WorldRuntimeIsolation;
            explicit Scope(std::uint64_t worldId)
                : m_previous(s_currentWorld), m_active(true)
            { s_currentWorld = worldId; }
            std::uint64_t m_previous = 0;
            bool m_active = false;
        };

        WorldRuntimeIsolation() = default;
        WorldRuntimeIsolation(const WorldRuntimeIsolation&) = delete;
        WorldRuntimeIsolation& operator=(const WorldRuntimeIsolation&) = delete;

        [[nodiscard]] bool RegisterWorld(WorldLifecycleManager& lifecycle)
        {
            World* world = lifecycle.GetWorld();
            if (!world || world->GetWorldId() == 0) return false;
            auto resources = std::make_unique<WorldResourceOwnership>();
            if (!resources->BindToLifecycle(lifecycle)) return false;

            std::scoped_lock lock(m_mutex);
            return m_partitions.emplace(world->GetWorldId(),
                Partition{std::move(resources)}).second;
        }

        void UnregisterWorld(std::uint64_t worldId) noexcept
        {
            if (!worldId) return;
            std::scoped_lock lock(m_mutex);
            const auto found = m_partitions.find(worldId);
            if (found == m_partitions.end()) return;
            found->second.resources->ReleaseWorld(worldId);
            m_partitions.erase(found);
        }

        [[nodiscard]] Scope Enter(std::uint64_t worldId) const
        {
            if (!worldId || (s_currentWorld != 0 && s_currentWorld != worldId))
                throw std::logic_error("A runtime scope cannot cross world boundaries.");
            {
                std::scoped_lock lock(m_mutex);
                if (m_partitions.find(worldId) == m_partitions.end())
                    throw std::out_of_range("World runtime isolation partition is not registered.");
            }
            return Scope(worldId);
        }

        // Lifecycle hooks may create or release world-owned resources, so they
        // must run under the same isolation boundary as normal system updates.
        [[nodiscard]] bool Initialize(WorldLifecycleManager& lifecycle,
            std::string* error = nullptr) const
        {
            World* world = lifecycle.GetWorld();
            if (!world || !IsRegistered(world->GetWorldId())) return false;
            auto scope = Enter(world->GetWorldId());
            (void)scope;
            return lifecycle.Initialize(error);
        }

        [[nodiscard]] bool Stop(WorldLifecycleManager& lifecycle) const
        {
            World* world = lifecycle.GetWorld();
            if (!world || !IsRegistered(world->GetWorldId())) return false;
            auto scope = Enter(world->GetWorldId());
            (void)scope;
            return lifecycle.Stop();
        }

        [[nodiscard]] bool Shutdown(WorldLifecycleManager& lifecycle) const
        {
            World* world = lifecycle.GetWorld();
            if (!world || !IsRegistered(world->GetWorldId())) return false;
            auto scope = Enter(world->GetWorldId());
            (void)scope;
            return lifecycle.Shutdown();
        }

        // The only supported isolated runtime tick: system callbacks execute
        // inside the selected world's thread-local boundary.
        [[nodiscard]] bool Tick(WorldLifecycleManager& lifecycle, float deltaSeconds) const
        {
            World* world = lifecycle.GetWorld();
            if (!world || !IsRegistered(world->GetWorldId())) return false;
            auto scope = Enter(world->GetWorldId());
            (void)scope;
            return lifecycle.Tick(deltaSeconds);
        }

        template<class Resource>
        [[nodiscard]] bool RegisterResource(std::uint64_t worldId, World& world,
            std::string key, std::shared_ptr<Resource> resource)
        {
            if (!worldId || world.GetWorldId() != worldId ||
                s_currentWorld != worldId) return false;
            std::scoped_lock lock(m_mutex);
            const auto found = m_partitions.find(worldId);
            return found != m_partitions.end() &&
                found->second.resources->RegisterOwner(world, std::move(key), std::move(resource));
        }

        template<class Resource>
        [[nodiscard]] WorldResourceOwnership::Lease<Resource>
        AcquireResource(std::uint64_t worldId, World& borrower, const std::string& key)
        {
            if (!worldId || borrower.GetWorldId() != worldId ||
                (s_currentWorld != 0 && s_currentWorld != worldId)) return {};
            std::scoped_lock lock(m_mutex);
            const auto found = m_partitions.find(worldId);
            return found == m_partitions.end()
                ? WorldResourceOwnership::Lease<Resource>{}
                : found->second.resources->Acquire<Resource>(borrower, key);
        }

        [[nodiscard]] bool IsRegistered(std::uint64_t worldId) const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_partitions.find(worldId) != m_partitions.end();
        }

        [[nodiscard]] std::size_t PartitionCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_partitions.size();
        }

        [[nodiscard]] static std::uint64_t CurrentWorldId() noexcept
        { return s_currentWorld; }

        [[nodiscard]] static bool IsWorldExecutionActive(std::uint64_t worldId) noexcept
        { return worldId != 0 && s_currentWorld == worldId; }

    private:
        mutable std::mutex m_mutex;
        std::unordered_map<std::uint64_t, Partition> m_partitions;
        inline static thread_local std::uint64_t s_currentWorld = 0;
    };
}
