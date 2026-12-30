#pragma once

#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"
#include "GPlatform/Input/InputSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <limits>

namespace GPlatform::Runtime
{
    struct MovementComponent
    {
        float velocity[3]{0.0f, 0.0f, 0.0f};
        float speed = 5.0f;
        bool useGameInput = true;
    };

    struct ActorMovementStateComponent { bool moving = false; };

    struct RuntimeTransformComponent
    {
        GPlatform::Transform::WorldTransform world;
        bool valid = false;
    };

    struct CameraComponent
    {
        float verticalFovRadians = 1.0471975512f;
        float aspectRatio = 16.0f / 9.0f;
        float nearPlane = 0.1f;
        float farPlane = 1000.0f;
        bool active = true;
        bool isPrimary = false;
        int priority = 0;
        std::array<float, 16> view{};
        std::array<float, 16> projection{};
        bool matricesValid = false;
    };

    class TransformSystem final
    {
    public:
        void Update(Scene::World& world, float)
        {
            GPlatform::Transform::TransformSystem transformSystem(world);
            // Adding the derived cache component changes archetype membership.
            // Iterate a stable ID snapshot rather than mutating an active query.
            const auto entities = world.Query().With<Scene::TransformComponent>().ToVector();
            for (const Scene::EntityId id : entities)
            {
                GPlatform::Transform::WorldTransform composed;
                if (!transformSystem.GetWorld(id, composed)) continue;
                auto* cached = world.GetComponent<RuntimeTransformComponent>(id);
                const bool created = cached == nullptr;
                if (created) cached = &world.AddComponent<RuntimeTransformComponent>(id);
                if (!cached) continue;
                const bool changed = !cached->valid || !std::equal(cached->world.matrix, cached->world.matrix + 16, composed.matrix);
                std::copy(composed.matrix, composed.matrix + 16, cached->world.matrix);
                cached->valid = true;
                if (changed && !created)
                    world.MarkComponentChanged<RuntimeTransformComponent>(id);
            }
        }
    };

    class MovementSystem final
    {
    public:
        void Update(Scene::World& world, float deltaSeconds, const Input::InputSystem* input)
        {
            if (!(deltaSeconds > 0.0f) || !std::isfinite(deltaSeconds)) return;
            // ActorMovementStateComponent may be added below, so iterate a stable
            // entity list rather than changing archetypes inside ForEach.
            const auto entities = world.Query().With<MovementComponent>()
                .With<Scene::TransformComponent>().ToVector();
            for (const Scene::EntityId entityId : entities)
            {
                auto* movementComponent = world.GetComponent<MovementComponent>(entityId);
                auto* transformComponent = world.GetComponent<Scene::TransformComponent>(entityId);
                if (!movementComponent || !transformComponent) continue;
                MovementComponent& movement = *movementComponent;
                Scene::TransformComponent& transform = *transformComponent;
                const std::array<float, 3> previousPosition{
                    transform.position[0], transform.position[1], transform.position[2]};
                float direction[3]{};
                if (movement.useGameInput && input &&
                    input->GetActiveContext() == Input::InputContext::Game)
                {
                    const auto down = [&](const char* action)
                    {
                        return input->GetActionState(Input::InputContext::Game, action).down;
                    };
                    direction[0] = static_cast<float>(down("MoveRight")) - static_cast<float>(down("MoveLeft"));
                    direction[1] = static_cast<float>(down("MoveUp")) - static_cast<float>(down("MoveDown"));
                    direction[2] = static_cast<float>(down("MoveBackward")) - static_cast<float>(down("MoveForward"));
                }

                const float lengthSquared = direction[0] * direction[0] +
                    direction[1] * direction[1] + direction[2] * direction[2];
                if (lengthSquared > 1.0f)
                {
                    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
                    for (float& axis : direction) axis *= inverseLength;
                }

                bool moving = false;
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    const float inputVelocity = direction[axis] * movement.speed;
                    const float effectiveVelocity = movement.velocity[axis] + inputVelocity;
                    moving = moving || std::fabs(effectiveVelocity) > 1.0e-5f;
                    transform.position[axis] += effectiveVelocity * deltaSeconds;
                }

                const bool transformChanged =
                    transform.position[0] != previousPosition[0] ||
                    transform.position[1] != previousPosition[1] ||
                    transform.position[2] != previousPosition[2];
                if (transformChanged)
                    world.MarkComponentChanged<Scene::TransformComponent>(entityId);

                if (const auto* actor = world.GetComponent<Scene::ActorKindComponent>(entityId))
                {
                    auto* state = world.GetComponent<ActorMovementStateComponent>(entityId);
                    if (!state) state = &world.AddComponent<ActorMovementStateComponent>(entityId);
                    const bool movementStateChanged = state->moving != moving;
                    if (!state->moving && moving)
                        world.PublishEvent(Scene::ActorMovementStartedEvent{entityId, actor->kind});
                    else if (state->moving && !moving)
                        world.PublishEvent(Scene::ActorMovementStoppedEvent{entityId, actor->kind});
                    state->moving = moving;
                    if (movementStateChanged)
                        world.MarkComponentChanged<ActorMovementStateComponent>(entityId);

                    const std::array<float, 3> currentPosition{
                        transform.position[0], transform.position[1], transform.position[2]};
                    const float dx = currentPosition[0] - previousPosition[0];
                    const float dy = currentPosition[1] - previousPosition[1];
                    const float dz = currentPosition[2] - previousPosition[2];
                    constexpr float positionEventThresholdSquared = 1.0e-8f;
                    if (dx * dx + dy * dy + dz * dz > positionEventThresholdSquared)
                        world.PublishEvent(Scene::ActorPositionChangedEvent{
                            entityId, actor->kind, previousPosition, currentPosition});
                }
            }
        }
    };

    class CameraSystem final
    {
    public:
        void Update(Scene::World& world, float)
        {
            GPlatform::Transform::TransformSystem transformSystem(world);
            // Camera matrices are derived runtime state. Use a stable ID snapshot
            // and journal only actual matrix/validity changes for downstream consumers.
            const auto entities = world.Query().With<CameraComponent>()
                .With<Scene::TransformComponent>().ToVector();
            for (const Scene::EntityId id : entities)
            {
                auto* camera = world.GetComponent<CameraComponent>(id);
                if (!camera) continue;
                const auto previousView = camera->view;
                const auto previousProjection = camera->projection;
                const bool previouslyValid = camera->matricesValid;
                bool valid = camera->active && camera->aspectRatio > 0.0f &&
                    camera->nearPlane > 0.0f && camera->farPlane > camera->nearPlane &&
                    camera->verticalFovRadians > 0.0f &&
                    camera->verticalFovRadians < 3.1415926535f;

                GPlatform::Transform::WorldTransform composed;
                if (valid && !transformSystem.GetWorld(id, composed)) valid = false;
                if (valid)
                {
                    const auto& m = composed.matrix;
                    const std::array<float, 3> position{m[3], m[7], m[11]};
                    std::array<float, 3> forward{m[2], m[6], m[10]};
                    const auto normalize = [](std::array<float, 3>& v)
                    {
                        const float length = std::sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
                        if (!(length > 1.0e-6f) || !std::isfinite(length)) return false;
                        for (float& value : v) value /= length;
                        return true;
                    };
                    valid = normalize(forward);
                    std::array<float, 3> right{m[0], m[4], m[8]};
                    if (valid)
                    {
                        const float projection = right[0]*forward[0] +
                            right[1]*forward[1] + right[2]*forward[2];
                        for (std::size_t axis = 0; axis < 3; ++axis)
                            right[axis] -= projection * forward[axis];
                        valid = normalize(right);
                    }
                    std::array<float, 3> up{};
                    if (valid)
                    {
                        up = {
                            forward[1]*right[2] - forward[2]*right[1],
                            forward[2]*right[0] - forward[0]*right[2],
                            forward[0]*right[1] - forward[1]*right[0]};
                        valid = normalize(up);
                    }
                    if (valid)
                    {
                        const auto dotPosition = [&](const std::array<float, 3>& axis)
                        {
                            return -(axis[0]*position[0] + axis[1]*position[1] + axis[2]*position[2]);
                        };
                        camera->view = {
                            right[0], right[1], right[2], dotPosition(right),
                            up[0], up[1], up[2], dotPosition(up),
                            forward[0], forward[1], forward[2], dotPosition(forward),
                            0.0f, 0.0f, 0.0f, 1.0f};
                        const float yScale = 1.0f / std::tan(camera->verticalFovRadians * 0.5f);
                        const float xScale = yScale / camera->aspectRatio;
                        const float depth = camera->farPlane / (camera->farPlane - camera->nearPlane);
                        camera->projection = {
                            xScale, 0.0f, 0.0f, 0.0f,
                            0.0f, yScale, 0.0f, 0.0f,
                            0.0f, 0.0f, depth, -camera->nearPlane * depth,
                            0.0f, 0.0f, 1.0f, 0.0f};
                    }
                }

                camera->matricesValid = valid;
                if (previouslyValid != camera->matricesValid ||
                    previousView != camera->view || previousProjection != camera->projection)
                    world.MarkComponentChanged<CameraComponent>(id);
            }
        }
    };

    // Only explicitly primary, enabled cameras participate. Highest priority wins;
    // equal priorities resolve to the smallest stable EntityId.
    inline Scene::EntityId SelectPrimaryCamera(const Scene::World& world) noexcept
    {
        Scene::EntityId selected = 0;
        int selectedPriority = (std::numeric_limits<int>::min)();
        for (const auto& entity : world.GetEntities())
        {
            if (!entity.enabled) continue;
            const auto* camera = world.GetComponent<CameraComponent>(entity.id);
            if (!camera || !camera->active || !camera->isPrimary) continue;
            if (selected == 0 || camera->priority > selectedPriority ||
                (camera->priority == selectedPriority && entity.id < selected))
            {
                selected = entity.id;
                selectedPriority = camera->priority;
            }
        }
        return selected;
    }

    inline void RegisterCoreGameplaySystems(Scene::SystemScheduler& scheduler)
    {
        (void)scheduler.RegisterSystem("Gameplay.Transform", 200,
            [](Scene::World& world, float dt) { TransformSystem{}.Update(world, dt); });
        (void)scheduler.RegisterSystem("Gameplay.Movement", 100,
            [&scheduler](Scene::World& world, float dt)
            {
                MovementSystem{}.Update(world, dt, scheduler.GetInputSystem());
            });
        (void)scheduler.RegisterSystem("Gameplay.Camera", 300,
            [](Scene::World& world, float dt) { CameraSystem{}.Update(world, dt); });
    }
}
