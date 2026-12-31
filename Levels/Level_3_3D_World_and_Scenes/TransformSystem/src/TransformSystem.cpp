#include "GPlatform/Transform/TransformSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <typeindex>
#include <vector>

namespace
{
    using Matrix4 = std::array<float, 16>;

    Matrix4 Multiply(const Matrix4& a, const Matrix4& b) noexcept
    {
        Matrix4 result{};
        for (std::size_t row = 0; row < 4; ++row)
            for (std::size_t column = 0; column < 4; ++column)
                for (std::size_t k = 0; k < 4; ++k)
                    result[row * 4 + column] += a[row * 4 + k] * b[k * 4 + column];
        return result;
    }

    Matrix4 MakeLocalMatrix(const GPlatform::Transform::TransformComponent& transform) noexcept
    {
        const float sx = std::sin(transform.rotation[0]);
        const float cx = std::cos(transform.rotation[0]);
        const float sy = std::sin(transform.rotation[1]);
        const float cy = std::cos(transform.rotation[1]);
        const float sz = std::sin(transform.rotation[2]);
        const float cz = std::cos(transform.rotation[2]);
        const float scaleX = transform.scale[0];
        const float scaleY = transform.scale[1];
        const float scaleZ = transform.scale[2];

        return Matrix4{
            cz * cy * scaleX, (cz * sy * sx - sz * cx) * scaleY, (cz * sy * cx + sz * sx) * scaleZ, transform.position[0],
            sz * cy * scaleX, (sz * sy * sx + cz * cx) * scaleY, (sz * sy * cx - cz * sx) * scaleZ, transform.position[1],
            -sy * scaleX,      cy * sx * scaleY,                  cy * cx * scaleZ,                  transform.position[2],
            0.0f, 0.0f, 0.0f, 1.0f
        };
    }

    Matrix4 ToMatrix(const float* values) noexcept
    {
        Matrix4 result{};
        std::copy(values, values + result.size(), result.begin());
        return result;
    }
}

namespace GPlatform::Transform
{
    bool TransformSystem::Ensure(const Scene::EntityId entity)
    {
        if (!m_mutableWorld || !m_mutableWorld->FindEntity(entity)) return false;
        if (!m_mutableWorld->HasComponent<TransformComponent>(entity))
            m_mutableWorld->AddComponent<TransformComponent>(entity);
        return true;
    }

    bool TransformSystem::SetLocal(const Scene::EntityId entity, const TransformComponent& transform)
    {
        if (!Ensure(entity)) return false;
        return m_mutableWorld && m_mutableWorld->UpdateComponent<TransformComponent>(entity,
            [&transform](TransformComponent& current) { current = transform; });
    }

    bool TransformSystem::GetLocal(const Scene::EntityId entity, TransformComponent& transform) const
    {
        if (!m_world || !m_world->FindEntity(entity)) return false;
        const auto* current = m_world->GetComponent<TransformComponent>(entity);
        if (!current) return false;
        transform = *current;
        return true;
    }

    bool TransformSystem::SameLocal(const TransformComponent& left,
        const TransformComponent& right) noexcept
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
            if (left.position[axis] != right.position[axis]
                || left.rotation[axis] != right.rotation[axis]
                || left.scale[axis] != right.scale[axis])
                return false;
        return true;
    }

    void TransformSystem::InvalidateSubtree(const Scene::EntityId entity) const
    {
        if (!m_world || entity == 0) return;

        std::vector<Scene::EntityId> pending{entity};
        while (!pending.empty())
        {
            const Scene::EntityId current = pending.back();
            pending.pop_back();

            const auto& children = m_world->GetChildren(current);
            pending.insert(pending.end(), children.begin(), children.end());

            if (m_worldCache.erase(current) != 0)
                ++m_statistics.invalidatedEntries;
        }
    }

    void TransformSystem::SynchronizeCache() const
    {
        if (!m_world) return;

        const Scene::WorldChangeBatch changes = m_world->ReadChangesSince(m_changeCursor);
        if (!changes.complete)
        {
            m_statistics.invalidatedEntries += m_worldCache.size();
            m_worldCache.clear();
            ++m_statistics.fullCacheInvalidations;
            m_changeCursor = m_world->GetChangeCursor();
            return;
        }

        for (const Scene::WorldChangeRecord& change : changes.changes)
        {
            const Scene::EntityId entity = change.entity.id;
            switch (change.kind)
            {
            case Scene::WorldChangeKind::EntityUpdated:
                // World::SetParent publishes EntityUpdated for the child. Invalidating
                // the complete subtree also covers ancestor-dependent world matrices.
                InvalidateSubtree(entity);
                break;
            case Scene::WorldChangeKind::ComponentCreated:
            case Scene::WorldChangeKind::ComponentUpdated:
            case Scene::WorldChangeKind::ComponentDestroyed:
                if (change.component == std::type_index(typeid(TransformComponent)))
                    InvalidateSubtree(entity);
                break;
            case Scene::WorldChangeKind::EntityDestroyed:
                if (m_worldCache.erase(entity) != 0)
                    ++m_statistics.invalidatedEntries;
                break;
            case Scene::WorldChangeKind::EntityCreated:
                break;
            }
        }
        m_changeCursor = changes.nextCursor;
    }

    bool TransformSystem::GetWorld(const Scene::EntityId entity, WorldTransform& result) const
    {
        if (!m_world || !m_world->FindEntity(entity)) return false;

        SynchronizeCache();

        // Validate the complete ancestor chain before trusting a cached descendant.
        // This catches legacy direct writes through World::GetComponent(), which do
        // not publish change-journal records. Matrix composition still stops at the
        // nearest valid cached ancestor after this inexpensive snapshot validation.
        std::vector<Scene::EntityId> chain;
        Scene::EntityId current = entity;
        std::size_t traversed = 0;
        while (current != 0)
        {
            if (++traversed > m_world->EntityCount()) return false;
            if (!m_world->FindEntity(current)) return false;

            const auto* local = m_world->GetComponent<TransformComponent>(current);
            if (!local) return false;

            const Scene::EntityId parent = m_world->GetParent(current);
            if (parent != 0 && !m_world->FindEntity(parent)) return false;

            const auto cached = m_worldCache.find(current);
            if (cached != m_worldCache.end()
                && (cached->second.parent != parent || !SameLocal(cached->second.local, *local)))
                InvalidateSubtree(current);

            chain.push_back(current);
            current = parent;
        }

        Matrix4 world{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };

        // chain is requested-entity first and root last. Reuse the first valid
        // cached entry, then compose only the descendants between it and the target.
        std::size_t firstToEvaluate = chain.size();
        for (std::size_t index = 0; index < chain.size(); ++index)
        {
            const auto cached = m_worldCache.find(chain[index]);
            if (cached == m_worldCache.end()) continue;
            world = ToMatrix(cached->second.worldMatrix);
            ++m_statistics.worldCacheHits;
            firstToEvaluate = index;
            break;
        }

        for (std::size_t index = firstToEvaluate; index > 0; --index)
        {
            const Scene::EntityId node = chain[index - 1];
            const auto* local = m_world->GetComponent<TransformComponent>(node);
            if (!local) return false;

            world = Multiply(world, MakeLocalMatrix(*local));

            CacheEntry entry;
            entry.local = *local;
            entry.parent = m_world->GetParent(node);
            std::copy(world.begin(), world.end(), entry.worldMatrix);
            m_worldCache.insert_or_assign(node, entry);
            ++m_statistics.worldEvaluations;
        }

        std::copy(world.begin(), world.end(), result.matrix);
        return true;
    }
}
