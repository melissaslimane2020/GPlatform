#pragma once

#include "GPlatform/Scene/World.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace GPlatform::Scene
{
    struct HierarchyValidationReport
    {
        std::vector<std::string> errors;
        [[nodiscard]] bool IsValid() const noexcept { return errors.empty(); }
    };

    // Operational hierarchy facade over World-owned parent/child indices.
    // World remains the single source of truth; this class never duplicates graph state.
    class WorldHierarchyManager final
    {
    public:
        explicit WorldHierarchyManager(World& world) noexcept : m_world(&world) {}

        [[nodiscard]] EntityId Parent(EntityId entity) const noexcept
        {
            return m_world && m_world->FindEntity(entity) ? m_world->GetParent(entity) : 0;
        }

        [[nodiscard]] bool GetWorldTransform(EntityId entity, WorldTransform& result) const
        {
            return m_world && m_world->GetWorldTransform(entity, result);
        }

        [[nodiscard]] std::vector<EntityId> Children(EntityId parent) const
        {
            if (!m_world || !m_world->FindEntity(parent)) return {};
            return m_world->GetChildren(parent);
        }

        [[nodiscard]] std::size_t SiblingIndex(EntityId entity) const noexcept
        {
            return m_world ? m_world->GetSiblingIndex(entity) : std::numeric_limits<std::size_t>::max();
        }

        [[nodiscard]] bool SetSiblingIndex(EntityId entity, std::size_t index)
        {
            return m_world && m_world->SetSiblingIndex(entity, index);
        }

        [[nodiscard]] bool MoveSiblingUp(EntityId entity)
        {
            const std::size_t index = SiblingIndex(entity);
            return index != std::numeric_limits<std::size_t>::max() &&
                index > 0 && SetSiblingIndex(entity, index - 1);
        }

        [[nodiscard]] bool MoveSiblingDown(EntityId entity)
        {
            if (!m_world) return false;
            const EntityId parent = Parent(entity);
            const auto siblings = Children(parent);
            const std::size_t index = SiblingIndex(entity);
            return parent != 0 && index != std::numeric_limits<std::size_t>::max() &&
                index + 1 < siblings.size() && SetSiblingIndex(entity, index + 1);
        }

        [[nodiscard]] bool MoveToFirstSibling(EntityId entity)
        {
            return SetSiblingIndex(entity, 0);
        }

        [[nodiscard]] bool MoveToLastSibling(EntityId entity)
        {
            if (!m_world) return false;
            const EntityId parent = Parent(entity);
            const auto siblings = Children(parent);
            return parent != 0 && !siblings.empty() && SetSiblingIndex(entity, siblings.size() - 1);
        }

        [[nodiscard]] std::vector<EntityId> Roots() const
        {
            std::vector<EntityId> result;
            if (!m_world) return result;
            for (const auto& entity : m_world->GetEntities())
                if (m_world->GetParent(entity.id) == 0) result.push_back(entity.id);
            std::sort(result.begin(), result.end());
            return result;
        }

        // Pre-order traversal. Sibling order is the order in World::GetChildren.
        [[nodiscard]] std::vector<EntityId> Descendants(EntityId root, bool includeRoot = false) const
        {
            std::vector<EntityId> result;
            if (!m_world || !m_world->FindEntity(root)) return result;
            std::vector<EntityId> pending;
            const auto& first = m_world->GetChildren(root);
            for (auto it = first.rbegin(); it != first.rend(); ++it) pending.push_back(*it);
            std::unordered_set<EntityId> visited{root};
            if (includeRoot) result.push_back(root);
            while (!pending.empty())
            {
                const EntityId current = pending.back();
                pending.pop_back();
                if (!visited.insert(current).second || !m_world->FindEntity(current)) continue;
                result.push_back(current);
                const auto& children = m_world->GetChildren(current);
                for (auto it = children.rbegin(); it != children.rend(); ++it) pending.push_back(*it);
            }
            return result;
        }

        // Ancestors are returned nearest-first, ending at the root.
        [[nodiscard]] std::vector<EntityId> Ancestors(EntityId entity) const
        {
            std::vector<EntityId> result;
            if (!m_world || !m_world->FindEntity(entity)) return result;
            std::unordered_set<EntityId> visited{entity};
            EntityId current = m_world->GetParent(entity);
            while (current != 0 && visited.insert(current).second && m_world->FindEntity(current))
            {
                result.push_back(current);
                current = m_world->GetParent(current);
            }
            return result;
        }

        [[nodiscard]] bool IsAncestor(EntityId ancestor, EntityId entity) const
        {
            if (ancestor == 0 || ancestor == entity || !m_world || !m_world->FindEntity(ancestor))
                return false;
            const auto ancestors = Ancestors(entity);
            return std::find(ancestors.begin(), ancestors.end(), ancestor) != ancestors.end();
        }

        [[nodiscard]] std::size_t Depth(EntityId entity) const
        {
            return Ancestors(entity).size();
        }

        // parent == 0 detaches the entity. World performs atomic index updates
        // and rejects invalid IDs, self-parenting, and cycles.
        [[nodiscard]] bool Reparent(EntityId entity, EntityId parent = 0)
        {
            return m_world && m_world->SetParent(entity, parent);
        }

        [[nodiscard]] bool Reparent(EntityHandle entity, EntityHandle parent = {})
        {
            return m_world && m_world->SetParent(entity, parent);
        }

        [[nodiscard]] bool Detach(EntityId entity) { return Reparent(entity, 0); }

        // World::DestroyEntity removes the complete child subtree child-first.
        [[nodiscard]] bool DestroySubtree(EntityId root)
        {
            return m_world && m_world->DestroyEntity(root);
        }

        // Enabled state is local on Entity; effective state is the conjunction
        // of the entity and every ancestor's local enabled flag.
        [[nodiscard]] bool SetEnabledRecursively(EntityId root, bool enabled)
        {
            if (!m_world || !m_world->FindEntity(root)) return false;
            for (const EntityId id : Descendants(root, true))
                if (Entity* entity = m_world->FindEntity(id)) entity->enabled = enabled;
            return true;
        }

        [[nodiscard]] bool IsEnabledInHierarchy(EntityId entity) const
        {
            if (!m_world) return false;
            const Entity* current = m_world->FindEntity(entity);
            if (!current || !current->enabled) return false;
            std::unordered_set<EntityId> visited{entity};
            EntityId parent = m_world->GetParent(entity);
            while (parent != 0)
            {
                if (!visited.insert(parent).second) return false;
                current = m_world->FindEntity(parent);
                if (!current || !current->enabled) return false;
                parent = m_world->GetParent(parent);
            }
            return true;
        }

        // Checks both directions of the World parent/child index, duplicate
        // child entries, dangling IDs, cycles, and reachability from roots.
        [[nodiscard]] HierarchyValidationReport Validate() const
        {
            HierarchyValidationReport report;
            if (!m_world)
            {
                report.errors.emplace_back("Hierarchy manager has no World.");
                return report;
            }

            std::unordered_set<EntityId> live;
            for (const auto& entity : m_world->GetEntities()) live.insert(entity.id);

            for (const auto& entity : m_world->GetEntities())
            {
                const EntityId parent = m_world->GetParent(entity.id);
                if (parent != 0)
                {
                    if (!live.contains(parent))
                        report.errors.emplace_back("Entity " + std::to_string(entity.id) + " has a missing parent.");
                    else
                    {
                        const auto& siblings = m_world->GetChildren(parent);
                        if (std::count(siblings.begin(), siblings.end(), entity.id) != 1)
                            report.errors.emplace_back("Parent/child index mismatch for entity " + std::to_string(entity.id) + ".");
                    }
                }

                const auto& children = m_world->GetChildren(entity.id);
                std::unordered_set<EntityId> uniqueChildren;
                for (const EntityId child : children)
                {
                    if (!uniqueChildren.insert(child).second)
                        report.errors.emplace_back("Duplicate child " + std::to_string(child) + ".");
                    if (!live.contains(child) || m_world->GetParent(child) != entity.id)
                        report.errors.emplace_back("Invalid child link from entity " + std::to_string(entity.id) + ".");
                }

                std::unordered_set<EntityId> chain{entity.id};
                EntityId ancestor = parent;
                while (ancestor != 0)
                {
                    if (!chain.insert(ancestor).second)
                    {
                        report.errors.emplace_back("Hierarchy cycle detected at entity " + std::to_string(entity.id) + ".");
                        break;
                    }
                    if (!live.contains(ancestor)) break;
                    ancestor = m_world->GetParent(ancestor);
                }
            }

            std::unordered_set<EntityId> reached;
            std::vector<EntityId> pending = Roots();
            while (!pending.empty())
            {
                const EntityId current = pending.back();
                pending.pop_back();
                if (!reached.insert(current).second) continue;
                for (const EntityId child : m_world->GetChildren(current)) pending.push_back(child);
            }
            if (reached.size() != live.size())
                report.errors.emplace_back("One or more entities are not reachable from a hierarchy root.");
            return report;
        }

    private:
        World* m_world = nullptr;
    };
}
