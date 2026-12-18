#pragma once

#include "GPlatform/Scene/World.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class EntityRelationshipKind : std::uint8_t
    {
        Reference,
        Dependency,
        Ownership
    };

    struct EntityRelationship
    {
        EntityId source = 0;
        EntityId target = 0;
        EntityRelationshipKind kind = EntityRelationshipKind::Reference;
        std::string label;
        friend bool operator==(const EntityRelationship&, const EntityRelationship&) = default;
    };

    // Adds typed, queryable relationships on top of a World. Hierarchy remains
    // represented by World::SetParent; ownership and dependency are distinct graphs.
    // The manager never owns the World and validates every endpoint before mutation.
    class EntityRelationshipManager final
    {
    public:
        explicit EntityRelationshipManager(World& world) noexcept : m_world(&world) {}

        [[nodiscard]] bool AddReference(EntityId source, EntityId target, std::string label = {})
        {
            return Add({source, target, EntityRelationshipKind::Reference, std::move(label)});
        }

        // A dependency means source requires target. Dependency edges must form a DAG.
        [[nodiscard]] bool AddDependency(EntityId source, EntityId target, std::string label = {})
        {
            return Add({source, target, EntityRelationshipKind::Dependency, std::move(label)});
        }

        // An entity can have at most one owner. Ownership is a separate acyclic graph.
        [[nodiscard]] bool SetOwner(EntityId owned, EntityId owner, std::string label = {})
        {
            PruneStaleRelationships();
            if (!ValidPair(owner, owned) || owner == owned ||
                WouldCreateCycle(owner, owned, EntityRelationshipKind::Ownership))
                return false;
            RemoveIncoming(owned, EntityRelationshipKind::Ownership);
            return Add({owner, owned, EntityRelationshipKind::Ownership, std::move(label)});
        }

        [[nodiscard]] bool Remove(EntityId source, EntityId target, EntityRelationshipKind kind)
        {
            PruneStaleRelationships();
            const auto oldSize = m_relationships.size();
            EraseRelationshipsIf([&](const EntityRelationship& r, const auto&) {
                return r.source == source && r.target == target && r.kind == kind;
            });
            return oldSize != m_relationships.size();
        }

        [[nodiscard]] std::size_t RemoveAll(EntityId entity)
        {
            PruneStaleRelationships();
            const auto oldSize = m_relationships.size();
            EraseRelationshipsIf([&](const EntityRelationship& r, const auto&) {
                return r.source == entity || r.target == entity;
            });
            return oldSize - m_relationships.size();
        }

        [[nodiscard]] const std::vector<EntityRelationship>& Relationships() const noexcept
        {
            PruneStaleRelationships();
            return m_relationships;
        }

        [[nodiscard]] std::vector<EntityRelationship> Outgoing(EntityId source,
            EntityRelationshipKind kind) const
        {
            return Filter([&](const EntityRelationship& r) { return r.source == source && r.kind == kind; });
        }

        [[nodiscard]] std::vector<EntityRelationship> Incoming(EntityId target,
            EntityRelationshipKind kind) const
        {
            return Filter([&](const EntityRelationship& r) { return r.target == target && r.kind == kind; });
        }

        [[nodiscard]] EntityId GetOwner(EntityId owned) const noexcept
        {
            PruneStaleRelationships();
            for (const auto& r : m_relationships)
                if (r.kind == EntityRelationshipKind::Ownership && r.target == owned
                    && m_world->FindEntity(r.source) && m_world->FindEntity(r.target))
                    return r.source;
            return 0;
        }

        [[nodiscard]] std::vector<EntityId> GetOwnedEntities(EntityId owner) const
        {
            PruneStaleRelationships();
            std::vector<EntityId> result;
            for (const auto& r : m_relationships)
                if (r.kind == EntityRelationshipKind::Ownership && r.source == owner
                    && m_world->FindEntity(r.target))
                    result.push_back(r.target);
            return result;
        }

        // Returns prerequisites before dependents; false indicates invalid/stale edges
        // or a dependency cycle. Independent entities retain deterministic ID ordering.
        [[nodiscard]] bool DependencyOrder(std::vector<EntityId>& order) const
        {
            PruneStaleRelationships();
            order.clear();
            std::unordered_map<EntityId, std::size_t> indegree;
            std::unordered_map<EntityId, std::vector<EntityId>> dependents;
            for (const auto& entity : m_world->GetEntities()) indegree.emplace(entity.id, 0);
            for (const auto& r : m_relationships)
            {
                if (r.kind != EntityRelationshipKind::Dependency) continue;
                if (!indegree.contains(r.source) || !indegree.contains(r.target)) return false;
                // source depends on target, therefore target must be emitted first.
                dependents[r.target].push_back(r.source);
                ++indegree[r.source];
            }
            std::vector<EntityId> ready;
            for (const auto& [id, degree] : indegree) if (degree == 0) ready.push_back(id);
            std::sort(ready.begin(), ready.end());
            while (!ready.empty())
            {
                const EntityId current = ready.front();
                ready.erase(ready.begin());
                order.push_back(current);
                auto found = dependents.find(current);
                if (found == dependents.end()) continue;
                std::sort(found->second.begin(), found->second.end());
                for (const EntityId dependent : found->second)
                    if (--indegree[dependent] == 0)
                    {
                        ready.push_back(dependent);
                        std::sort(ready.begin(), ready.end());
                    }
            }
            if (order.size() != indegree.size()) { order.clear(); return false; }
            return true;
        }

        // Explicit cascade operation: removes the owned subtree child-first, then
        // clears every relationship touching each destroyed entity.
        [[nodiscard]] bool DestroyOwnedSubtree(EntityId root)
        {
            PruneStaleRelationships();
            if (!m_world->FindEntity(root)) return false;
            std::vector<EntityId> pending{root}, postOrder;
            std::unordered_set<EntityId> visited;
            while (!pending.empty())
            {
                const EntityId current = pending.back();
                pending.pop_back();
                if (!visited.insert(current).second) continue;
                postOrder.push_back(current);
                for (const EntityId child : GetOwnedEntities(current)) pending.push_back(child);
            }
            for (auto it = postOrder.rbegin(); it != postOrder.rend(); ++it)
            {
                RemoveAll(*it);
                if (!m_world->DestroyEntity(*it)) return false;
            }
            return true;
        }

    private:
        World* m_world;
        mutable std::vector<EntityRelationship> m_relationships;
        // Kept parallel to m_relationships so the public relationship value type
        // remains source-compatible while endpoint identity remains generation-safe.
        mutable std::vector<std::pair<EntityHandle, EntityHandle>> m_endpointHandles;

        template<class Predicate>
        void EraseRelationshipsIf(Predicate predicate) const noexcept
        {
            for (std::size_t index = 0; index < m_relationships.size();)
            {
                if (predicate(m_relationships[index], m_endpointHandles[index]))
                {
                    m_relationships.erase(m_relationships.begin() + static_cast<std::ptrdiff_t>(index));
                    m_endpointHandles.erase(m_endpointHandles.begin() + static_cast<std::ptrdiff_t>(index));
                }
                else ++index;
            }
        }

        // Reconcile against generation-aware handles on every public graph access.
        // This also catches direct World::DestroyEntity calls that bypass the manager.
        void PruneStaleRelationships() const noexcept
        {
            if (!m_world) { m_relationships.clear(); m_endpointHandles.clear(); return; }
            EraseRelationshipsIf([&](const EntityRelationship&, const auto& handles) {
                return !m_world->IsAlive(handles.first) || !m_world->IsAlive(handles.second);
            });
        }

        [[nodiscard]] bool ValidPair(EntityId source, EntityId target) const noexcept
        {
            return m_world && m_world->FindEntity(source) && m_world->FindEntity(target);
        }

        [[nodiscard]] bool Add(EntityRelationship relationship)
        {
            PruneStaleRelationships();
            if (!ValidPair(relationship.source, relationship.target) ||
                relationship.source == relationship.target) return false;
            const EntityHandle sourceHandle = m_world->GetHandle(relationship.source);
            const EntityHandle targetHandle = m_world->GetHandle(relationship.target);
            if (!sourceHandle || !targetHandle) return false;
            if (relationship.kind != EntityRelationshipKind::Reference &&
                WouldCreateCycle(relationship.source, relationship.target, relationship.kind)) return false;
            if (std::find(m_relationships.begin(), m_relationships.end(), relationship) != m_relationships.end())
                return false;
            if (relationship.kind == EntityRelationshipKind::Ownership &&
                GetOwner(relationship.target) != 0) return false;
            m_relationships.push_back(std::move(relationship));
            try
            {
                m_endpointHandles.emplace_back(sourceHandle, targetHandle);
            }
            catch (...)
            {
                m_relationships.pop_back();
                throw;
            }
            return true;
        }

        void RemoveIncoming(EntityId target, EntityRelationshipKind kind)
        {
            EraseRelationshipsIf([&](const EntityRelationship& r, const auto&) {
                return r.target == target && r.kind == kind;
            });
        }

        [[nodiscard]] bool WouldCreateCycle(EntityId source, EntityId target,
            EntityRelationshipKind kind) const
        {
            // New edge source -> target creates a cycle iff source is reachable from target.
            std::vector<EntityId> pending{target};
            std::unordered_set<EntityId> visited;
            while (!pending.empty())
            {
                const EntityId current = pending.back();
                pending.pop_back();
                if (current == source) return true;
                if (!visited.insert(current).second) continue;
                for (const auto& r : m_relationships)
                    if (r.kind == kind && r.source == current) pending.push_back(r.target);
            }
            return false;
        }

        template<class Predicate>
        [[nodiscard]] std::vector<EntityRelationship> Filter(Predicate predicate) const
        {
            PruneStaleRelationships();
            std::vector<EntityRelationship> result;
            for (const auto& r : m_relationships)
                if (m_world->FindEntity(r.source) && m_world->FindEntity(r.target) && predicate(r))
                    result.push_back(r);
            return result;
        }
    };
}
