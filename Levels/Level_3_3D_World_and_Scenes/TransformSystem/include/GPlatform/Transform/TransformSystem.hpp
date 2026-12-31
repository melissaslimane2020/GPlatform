#pragma once

#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Transform/TransformComponent.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace GPlatform::Transform
{
    struct TransformCacheStatistics
    {
        std::uint64_t worldCacheHits = 0;
        std::uint64_t worldEvaluations = 0;
        std::uint64_t invalidatedEntries = 0;
        std::uint64_t fullCacheInvalidations = 0;
    };

    // The sole owner of local/world transform operations for ECS entities.
    // Entity identity and parent relationships remain owned by Scene::World.
    // The cache is instance-local and observes the world's change journal.
    class TransformSystem final
    {
    public:
        explicit TransformSystem(Scene::World& world) noexcept
            : m_world(&world), m_mutableWorld(&world), m_changeCursor(world.GetChangeCursor()) {}

        // Read-only construction supports editor inspection paths that receive a
        // const Scene without granting mutation access to its World.
        explicit TransformSystem(const Scene::World& world) noexcept
            : m_world(&world), m_changeCursor(world.GetChangeCursor()) {}

        // Local transforms are parent-relative. Scene::World is the sole owner of
        // parent/child links and rejects self-parenting, invalid parents and cycles.
        // SetParent(child, 0) detaches a child without changing its local transform.
        [[nodiscard]] bool Ensure(Scene::EntityId entity);
        [[nodiscard]] bool SetLocal(Scene::EntityId entity, const TransformComponent& transform);
        [[nodiscard]] bool GetLocal(Scene::EntityId entity, TransformComponent& transform) const;
        // Computes parentWorld * localMatrix (row-major storage, column-vector
        // convention). Cached descendants are invalidated when a local transform
        // or any ancestor relationship changes; deleted entities are never readable.
        [[nodiscard]] bool GetWorld(Scene::EntityId entity, WorldTransform& transform) const;

        [[nodiscard]] TransformCacheStatistics GetCacheStatistics() const noexcept
        {
            return m_statistics;
        }

    private:
        struct CacheEntry
        {
            TransformComponent local;
            Scene::EntityId parent = 0;
            float worldMatrix[16]{};
        };

        const Scene::World* m_world = nullptr;
        Scene::World* m_mutableWorld = nullptr;
        mutable std::unordered_map<Scene::EntityId, CacheEntry> m_worldCache;
        mutable std::uint64_t m_changeCursor = 0;
        mutable TransformCacheStatistics m_statistics{};

        void SynchronizeCache() const;
        void InvalidateSubtree(Scene::EntityId entity) const;
        [[nodiscard]] static bool SameLocal(const TransformComponent& left,
            const TransformComponent& right) noexcept;
    };
}
