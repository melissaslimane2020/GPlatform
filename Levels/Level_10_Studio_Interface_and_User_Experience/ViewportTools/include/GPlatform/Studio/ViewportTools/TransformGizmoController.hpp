#pragma once

#include "GPlatform/Scene/SceneChangeHistory.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <array>
#include <functional>
#include <string>

namespace GPlatform::Studio::ViewportTools
{
    enum class TransformGizmoMode : unsigned char
    {
        Translate,
        Rotate,
        Scale
    };

    // Axis constraints are expressed in the selected entity's parent-local space.
    enum class TransformGizmoAxis : unsigned char
    {
        X, Y, Z, XY, XZ, YZ, XYZ
    };

    struct TransformGizmoDelta
    {
        // Translation is in parent-local units.
        std::array<float, 3> translation{0.0f, 0.0f, 0.0f};
        // Rotation is an additive Euler delta in radians, matching TransformComponent.
        std::array<float, 3> rotationRadians{0.0f, 0.0f, 0.0f};
        // Scale is multiplicative relative to the value captured at Begin().
        std::array<float, 3> scaleFactors{1.0f, 1.0f, 1.0f};
    };

    // Coordinates a viewport gesture without owning or mutating renderer state.
    // During a drag, the preview sink receives an overlay transform; the live
    // Scene::World is changed only once, through SceneChangeHistory::Apply at Commit.
    class TransformGizmoController final
    {
    public:
        // Passing nullptr to the sink clears the transient viewport overlay.
        // A sink may reject an update; the controller then preserves the prior preview.
        using PreviewSink = std::function<bool(Scene::EntityHandle, const Transform::TransformComponent*)>;

        TransformGizmoController(Scene::World& world, Transform::TransformSystem& transforms,
            Scene::SceneChangeHistory& history, PreviewSink previewSink = {});

        [[nodiscard]] bool Begin(Scene::EntityHandle target, TransformGizmoMode mode,
            TransformGizmoAxis axis = TransformGizmoAxis::XYZ);

        // Delta is cumulative from the start of the gesture, not incremental per frame.
        [[nodiscard]] bool Update(const TransformGizmoDelta& delta);

        // Commits exactly one reversible scene command. Empty means no effective change.
        [[nodiscard]] Scene::SceneChangeStatus Commit(std::string description = {});
        // Discards the preview without touching the live scene or history.
        [[nodiscard]] bool Cancel() noexcept;

        [[nodiscard]] bool IsActive() const noexcept { return m_active; }
        [[nodiscard]] Scene::EntityHandle Target() const noexcept { return m_target; }
        [[nodiscard]] const Transform::TransformComponent& PreviewTransform() const noexcept { return m_preview; }

    private:
        Scene::World* m_world = nullptr;
        Transform::TransformSystem* m_transforms = nullptr;
        Scene::SceneChangeHistory* m_history = nullptr;
        PreviewSink m_previewSink;
        Scene::EntityHandle m_target{};
        TransformGizmoMode m_mode = TransformGizmoMode::Translate;
        TransformGizmoAxis m_axis = TransformGizmoAxis::XYZ;
        Transform::TransformComponent m_before{};
        Transform::TransformComponent m_preview{};
        bool m_active = false;

        [[nodiscard]] static bool AffectsAxis(TransformGizmoAxis axis, std::size_t component) noexcept;
        [[nodiscard]] static bool IsFinite(const TransformGizmoDelta& delta) noexcept;
        [[nodiscard]] bool PublishPreview(const Transform::TransformComponent* value) noexcept;
        void Reset() noexcept;
    };
}
