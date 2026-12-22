#include "GPlatform/Studio/ViewportTools/TransformGizmoController.hpp"

#include <cassert>
#include <cmath>

using namespace GPlatform;

int main()
{
    Scene::World world;
    const auto entity = world.CreateEntity("Gizmo target");
    Transform::TransformComponent initial{};
    initial.position[0] = 1.0f;
    initial.rotation[1] = 0.25f;
    initial.scale[2] = 2.0f;
    world.AddComponent<Transform::TransformComponent>(entity, initial);

    Transform::TransformSystem transforms(world);
    Scene::SceneChangeHistory history;
    Transform::TransformComponent preview{};
    bool previewVisible = false;
    Studio::ViewportTools::TransformGizmoController gizmo(
        world, transforms, history,
        [&](Scene::EntityHandle handle, const Transform::TransformComponent* value)
        {
            assert(world.IsAlive(handle));
            previewVisible = value != nullptr;
            if (value) preview = *value;
            return true;
        });

    const auto handle = world.GetHandle(entity);
    assert(gizmo.Begin(handle, Studio::ViewportTools::TransformGizmoMode::Translate,
        Studio::ViewportTools::TransformGizmoAxis::X));
    Studio::ViewportTools::TransformGizmoDelta move{};
    move.translation[0] = 4.0f;
    move.translation[1] = 100.0f; // ignored by the X-axis constraint
    assert(gizmo.Update(move));
    assert(previewVisible && preview.position[0] == 5.0f && preview.position[1] == 0.0f);

    Transform::TransformComponent live{};
    assert(transforms.GetLocal(entity, live));
    assert(live.position[0] == 1.0f); // drag preview never mutates the live scene
    assert(gizmo.Commit("Move along X") == Scene::SceneChangeStatus::Applied);
    assert(!gizmo.IsActive() && !previewVisible);
    assert(transforms.GetLocal(entity, live) && live.position[0] == 5.0f);
    assert(history.CanUndo());

    // A component removed by another scene operation must not be recreated by
    // an old history command through TransformSystem::Ensure.
    assert(world.RemoveComponent<Transform::TransformComponent>(entity));
    assert(history.Undo() == Scene::SceneChangeStatus::Failed);
    assert(!world.HasComponent<Transform::TransformComponent>(entity));
    world.AddComponent<Transform::TransformComponent>(entity, live);

    assert(history.Undo() == Scene::SceneChangeStatus::Undone);
    assert(transforms.GetLocal(entity, live) && live.position[0] == 1.0f);
    assert(history.Redo() == Scene::SceneChangeStatus::Redone);
    assert(transforms.GetLocal(entity, live) && live.position[0] == 5.0f);

    assert(gizmo.Begin(handle, Studio::ViewportTools::TransformGizmoMode::Rotate,
        Studio::ViewportTools::TransformGizmoAxis::Y));
    Studio::ViewportTools::TransformGizmoDelta rotate{};
    rotate.rotationRadians[1] = 0.5f;
    assert(gizmo.Update(rotate));
    assert(gizmo.Commit("Rotate around Y") == Scene::SceneChangeStatus::Applied);
    assert(transforms.GetLocal(entity, live));
    assert(std::abs(live.rotation[1] - 0.75f) < 1.0e-6f);

    assert(gizmo.Begin(handle, Studio::ViewportTools::TransformGizmoMode::Scale,
        Studio::ViewportTools::TransformGizmoAxis::Z));
    Studio::ViewportTools::TransformGizmoDelta scale{};
    scale.scaleFactors[2] = 3.0f;
    assert(gizmo.Update(scale));
    assert(gizmo.Cancel());
    assert(transforms.GetLocal(entity, live) && live.scale[2] == 2.0f);

    assert(gizmo.Begin(handle, Studio::ViewportTools::TransformGizmoMode::Scale,
        Studio::ViewportTools::TransformGizmoAxis::Z));
    scale.scaleFactors[2] = 0.0f;
    assert(!gizmo.Update(scale));
    assert(gizmo.Cancel());

    const auto stale = world.GetHandle(entity);
    assert(world.DestroyEntity(entity));
    assert(!gizmo.Begin(stale, Studio::ViewportTools::TransformGizmoMode::Translate));
    return 0;
}
