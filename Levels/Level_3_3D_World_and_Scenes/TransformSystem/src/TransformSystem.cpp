#include "GPlatform/Transform/TransformSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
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
}

namespace GPlatform::Transform
{
    bool TransformSystem::Ensure(const Scene::EntityId entity)
    {
        if (!m_world || !m_world->FindEntity(entity)) return false;
        if (!m_world->HasComponent<TransformComponent>(entity))
            m_world->AddComponent<TransformComponent>(entity);
        return true;
    }

    bool TransformSystem::SetLocal(const Scene::EntityId entity, const TransformComponent& transform)
    {
        if (!Ensure(entity)) return false;
        return m_world->UpdateComponent<TransformComponent>(entity,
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

    bool TransformSystem::GetWorld(const Scene::EntityId entity, WorldTransform& result) const
    {
        if (!m_world || !m_world->FindEntity(entity)) return false;
        std::vector<Scene::EntityId> chain;
        Scene::EntityId current = entity;
        std::size_t traversed = 0;
        while (current != 0)
        {
            if (++traversed > m_world->EntityCount()) return false;
            chain.push_back(current);
            current = m_world->GetParent(current);
            if (current != 0 && !m_world->FindEntity(current)) return false;
        }

        Matrix4 world{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            const auto* local = m_world->GetComponent<TransformComponent>(*it);
            if (!local) return false;
            world = Multiply(world, MakeLocalMatrix(*local));
        }
        std::copy(world.begin(), world.end(), result.matrix);
        return true;
    }
}
