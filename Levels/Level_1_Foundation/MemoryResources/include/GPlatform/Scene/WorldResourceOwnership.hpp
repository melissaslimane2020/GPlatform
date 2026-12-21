#pragma once

#include "GPlatform/Scene/WorldLifecycleManager.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct WorldResourceOwnershipRecord
    {
        std::string key;
        std::uint64_t ownerWorld = 0;
        std::string resourceType;
        std::size_t leases = 0;
        bool ownerActive = false;
    };

    struct WorldResourceOwnershipStats
    {
        std::size_t ownedResources = 0;
        std::size_t activeLeases = 0;
        std::size_t pendingReleaseResources = 0;
    };

    // A world is the exclusive owner of an adopted resource. Other worlds may
    // explicitly acquire leases; those leases keep the resource alive after the
    // owner begins disposal. The final lease release completes reclamation.
    class WorldResourceOwnership final
    {
        struct Entry
        {
            std::uint64_t ownerWorld = 0;
            std::type_index type{typeid(void)};
            std::shared_ptr<void> resource;
            std::size_t leases = 0;
            bool ownerActive = true;
        };

        struct State
        {
            using EntryMap = std::unordered_map<std::string, Entry>;
            mutable std::mutex mutex;
            EntryMap entries;
            std::unordered_map<std::uint64_t, const World*> registeredWorlds;
        };

    public:
        template<class Resource>
        class Lease final
        {
        public:
            Lease() = default;
            Lease(const Lease&) = delete;
            Lease& operator=(const Lease&) = delete;

            Lease(Lease&& other) noexcept
                : m_state(std::move(other.m_state)), m_key(std::move(other.m_key)),
                  m_resource(std::move(other.m_resource)) {}

            Lease& operator=(Lease&& other) noexcept
            {
                if (this != &other)
                {
                    Reset();
                    m_state = std::move(other.m_state);
                    m_key = std::move(other.m_key);
                    m_resource = std::move(other.m_resource);
                }
                return *this;
            }

            ~Lease() { Reset(); }

            [[nodiscard]] Resource* Get() const noexcept { return m_resource.get(); }
            [[nodiscard]] Resource& operator*() const { return *m_resource; }
            [[nodiscard]] Resource* operator->() const noexcept { return m_resource.get(); }
            [[nodiscard]] explicit operator bool() const noexcept { return static_cast<bool>(m_resource); }
            [[nodiscard]] const std::shared_ptr<Resource>& Shared() const noexcept { return m_resource; }

            void Reset() noexcept
            {
                if (!m_resource) return;
                if (auto state = m_state.lock())
                {
                    typename State::EntryMap::node_type retired;
                    {
                        std::scoped_lock lock(state->mutex);
                        const auto found = state->entries.find(m_key);
                        if (found != state->entries.end())
                        {
                            auto& entry = found->second;
                            if (entry.leases > 0) --entry.leases;
                            if (!entry.ownerActive && entry.leases == 0)
                                retired = state->entries.extract(found);
                        }
                    }
                    // The extracted node and its resource are destroyed outside the lock.
                }
                m_resource.reset();
                m_key.clear();
                m_state.reset();
            }

        private:
            friend class WorldResourceOwnership;
            Lease(const std::shared_ptr<State>& state, std::string key,
                std::shared_ptr<Resource> resource)
                : m_state(state), m_key(std::move(key)), m_resource(std::move(resource)) {}

            std::weak_ptr<State> m_state;
            std::string m_key;
            std::shared_ptr<Resource> m_resource;
        };

        WorldResourceOwnership() : m_state(std::make_shared<State>()) {}
        WorldResourceOwnership(const WorldResourceOwnership&) = delete;
        WorldResourceOwnership& operator=(const WorldResourceOwnership&) = delete;

        // Register this cleanup before initialization. WorldLifecycleManager
        // invokes it on stop, failed initialization, reset, and shutdown.
        [[nodiscard]] bool BindToLifecycle(WorldLifecycleManager& lifecycle)
        {
            const std::weak_ptr<State> weak = m_state;
            return lifecycle.AddCleanup([weak](World& world)
            {
                if (auto state = weak.lock())
                    ReleaseWorldState(*state, world.GetWorldId());
            });
        }

        // World identity is an explicit capability, not merely a caller-supplied
        // numeric ID. Registration must be removed when the World is no longer live.
        [[nodiscard]] bool RegisterWorld(World& world)
        {
            const auto id = world.GetWorldId();
            if (!id) return false;
            std::scoped_lock lock(m_state->mutex);
            const auto [it, inserted] = m_state->registeredWorlds.emplace(id, &world);
            return inserted || it->second == &world;
        }

        [[nodiscard]] bool IsRegisteredWorld(const World& world) const noexcept
        {
            const auto id = world.GetWorldId();
            if (!id) return false;
            std::scoped_lock lock(m_state->mutex);
            const auto found = m_state->registeredWorlds.find(id);
            return found != m_state->registeredWorlds.end() && found->second == &world;
        }

        // Unregistration also releases resources owned by this world and invalidates
        // its ability to borrow from other worlds.
        void UnregisterWorld(World& world) noexcept
        {
            ReleaseWorldState(*m_state, world.GetWorldId(), &world);
        }

        template<class Resource>
        [[nodiscard]] bool RegisterOwner(World& world, std::string key,
            std::shared_ptr<Resource> resource)
        {
            if (!world.GetWorldId() || key.empty() || !resource) return false;
            std::scoped_lock lock(m_state->mutex);
            const auto [worldIt, worldInserted] =
                m_state->registeredWorlds.emplace(world.GetWorldId(), &world);
            if (!worldInserted && worldIt->second != &world) return false;
            const auto found = m_state->entries.find(key);
            if (found != m_state->entries.end()) return false;
            m_state->entries.emplace(std::move(key), Entry{
                world.GetWorldId(), std::type_index(typeid(Resource)),
                std::move(resource), 0, true});
            return true;
        }

        // Cross-world use is explicit: acquiring a lease never transfers ownership.
        template<class Resource>
        [[nodiscard]] Lease<Resource> Acquire(World& borrower, const std::string& key)
        {
            if (!borrower.GetWorldId() || key.empty()) return {};
            // Copy before changing the count: allocation failure cannot leak a lease.
            std::string leaseKey(key);
            std::scoped_lock lock(m_state->mutex);
            const auto registered = m_state->registeredWorlds.find(borrower.GetWorldId());
            if (registered == m_state->registeredWorlds.end() || registered->second != &borrower)
                return {};
            const auto found = m_state->entries.find(key);
            if (found == m_state->entries.end()) return {};
            auto& entry = found->second;
            if (!entry.ownerActive || entry.type != std::type_index(typeid(Resource)) ||
                entry.leases == std::numeric_limits<std::size_t>::max())
                return {};
            auto resource = std::static_pointer_cast<Resource>(entry.resource);
            Lease<Resource> lease(m_state, std::move(leaseKey), std::move(resource));
            ++entry.leases;
            return lease;
        }

        // Manual release is idempotent and follows the same deferred-reclamation
        // rule as lifecycle cleanup.
        void ReleaseWorld(std::uint64_t worldId) noexcept
        {
            if (!worldId) return;
            ReleaseWorldState(*m_state, worldId);
        }

        [[nodiscard]] bool IsOwnedBy(const std::string& key, std::uint64_t worldId) const noexcept
        {
            std::scoped_lock lock(m_state->mutex);
            const auto found = m_state->entries.find(key);
            return found != m_state->entries.end() && found->second.ownerActive
                && found->second.ownerWorld == worldId;
        }

        [[nodiscard]] std::size_t ResourceCount() const noexcept
        {
            std::scoped_lock lock(m_state->mutex);
            return m_state->entries.size();
        }

        [[nodiscard]] std::vector<WorldResourceOwnershipRecord> SnapshotEntries() const
        {
            std::vector<WorldResourceOwnershipRecord> result;
            std::scoped_lock lock(m_state->mutex);
            result.reserve(m_state->entries.size());
            for (const auto& [key, entry] : m_state->entries)
                result.push_back({key, entry.ownerWorld, entry.type.name(), entry.leases, entry.ownerActive});
            std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.key < b.key; });
            return result;
        }

        [[nodiscard]] WorldResourceOwnershipStats Stats() const noexcept
        {
            WorldResourceOwnershipStats result;
            std::scoped_lock lock(m_state->mutex);
            for (const auto& [key, entry] : m_state->entries)
            {
                (void)key;
                result.activeLeases += entry.leases;
                if (entry.ownerActive) ++result.ownedResources;
                else ++result.pendingReleaseResources;
            }
            return result;
        }

    private:
        std::shared_ptr<State> m_state;

        static void ReleaseWorldState(State& state, std::uint64_t worldId,
            const World* expectedWorld = nullptr) noexcept
        {
            for (;;)
            {
                typename State::EntryMap::node_type retired;
                {
                    std::scoped_lock lock(state.mutex);
                    auto found = state.entries.end();
                    for (auto it = state.entries.begin(); it != state.entries.end(); ++it)
                    {
                        if (it->second.ownerWorld != worldId || !it->second.ownerActive)
                            continue;
                        it->second.ownerActive = false;
                        if (it->second.leases == 0)
                        {
                            found = it;
                            break;
                        }
                    }
                    if (found == state.entries.end())
                    {
                        const auto registered = state.registeredWorlds.find(worldId);
                        if (registered != state.registeredWorlds.end() &&
                            (!expectedWorld || registered->second == expectedWorld))
                            state.registeredWorlds.erase(registered);
                        return;
                    }
                    retired = state.entries.extract(found);
                }
                // The extracted node and its resource are destroyed outside the lock.
            }
        }
    };
}
