#pragma once

#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Transform/TransformComponent.hpp"

namespace GPlatform::Transform
{
    // The sole owner of local/world transform operations for ECS entities.
    // Entity identity and parent relationships remain owned by Scene::World.
    class TransformSystem final
    {
    public:
        explicit TransformSystem(Scene::World& world) noexcept : m_world(&world) {}

        [[nodiscard]] bool Ensure(Scene::EntityId entity);
        [[nodiscard]] bool SetLocal(Scene::EntityId entity, const TransformComponent& transform);
        [[nodiscard]] bool GetLocal(Scene::EntityId entity, TransformComponent& transform) const;
        [[nodiscard]] bool GetWorld(Scene::EntityId entity, WorldTransform& transform) const;

    private:
        Scene::World* m_world = nullptr;
    };
}
