#include "GPlatform/Studio/ViewportTools/TransformGizmoController.hpp"

#include <cmath>
#include <utility>

namespace GPlatform::Studio::ViewportTools
{
    TransformGizmoController::TransformGizmoController(Scene::World& world,
        Transform::TransformSystem& transforms, Scene::SceneChangeHistory& history,
        PreviewSink previewSink)
        : m_world(&world), m_transforms(&transforms), m_history(&history),
          m_previewSink(std::move(previewSink))
    {
    }

    bool TransformGizmoController::Begin(Scene::EntityHandle target,
        TransformGizmoMode mode, TransformGizmoAxis axis)
    {
        if (m_active || !m_world || !m_transforms || !m_history || !m_world->IsAlive(target))
            return false;

        switch (mode)
        {
        case TransformGizmoMode::Translate:
        case TransformGizmoMode::Rotate:
        case TransformGizmoMode::Scale:
            break;
        default:
            return false;
        }

        switch (axis)
        {
        case TransformGizmoAxis::X:
        case TransformGizmoAxis::Y:
        case TransformGizmoAxis::Z:
        case TransformGizmoAxis::XY:
        case TransformGizmoAxis::XZ:
        case TransformGizmoAxis::YZ:
        case TransformGizmoAxis::XYZ:
            break;
        default:
            return false;
        }

        Transform::TransformComponent current{};
        if (!m_world->HasComponent<Transform::TransformComponent>(target)
            || !m_transforms->GetLocal(target.id, current))
            return false;

        m_target = target;
        m_mode = mode;
        m_axis = axis;
        m_before = current;
        m_preview = current;
        m_active = true;
        if (!PublishPreview(&m_preview))
        {
            Reset();
            return false;
        }
        return true;
    }

    bool TransformGizmoController::Update(const TransformGizmoDelta& delta)
    {
        if (!m_active || !m_world || !m_world->IsAlive(m_target) || !IsFinite(delta))
            return false;

        auto next = m_before;
        for (std::size_t i = 0; i < 3; ++i)
        {
            if (!AffectsAxis(m_axis, i))
                continue;

            switch (m_mode)
            {
            case TransformGizmoMode::Translate:
                next.position[i] = m_before.position[i] + delta.translation[i];
                break;
            case TransformGizmoMode::Rotate:
                next.rotation[i] = m_before.rotation[i] + delta.rotationRadians[i];
                break;
            case TransformGizmoMode::Scale:
                if (delta.scaleFactors[i] <= 1.0e-6f)
                    return false;
                next.scale[i] = m_before.scale[i] * delta.scaleFactors[i];
                break;
            default:
                return false;
            }
            if (!std::isfinite(next.position[i]) || !std::isfinite(next.rotation[i])
                || !std::isfinite(next.scale[i]))
                return false;
        }

        const auto previous = m_preview;
        m_preview = next;
        if (!PublishPreview(&m_preview))
        {
            m_preview = previous;
            return false;
        }
        return true;
    }

    Scene::SceneChangeStatus TransformGizmoController::Commit(std::string description)
    {
        if (!m_active || !m_world || !m_transforms || !m_history
            || !m_world->IsAlive(m_target))
            return Scene::SceneChangeStatus::Invalid;

        const bool changed =
            m_before.position != m_preview.position ||
            m_before.rotation != m_preview.rotation ||
            m_before.scale != m_preview.scale;
        if (!changed)
        {
            (void)PublishPreview(nullptr);
            Reset();
            return Scene::SceneChangeStatus::Empty;
        }

        auto* world = m_world;
        auto* transforms = m_transforms;
        const auto target = m_target;
        auto writer = [world, transforms, target](const Transform::TransformComponent& value)
        {
            // EntityHandle validates both world identity and generation. The
            // TransformSystem remains the sole writer of local transform data.
            return world && transforms && world->IsAlive(target)
                && world->HasComponent<Transform::TransformComponent>(target)
                && transforms->SetLocal(target.id, value);
        };

        auto command = Scene::MakeScenePropertyChange<Transform::TransformComponent>(
            "Transform", std::to_string(target.id), "localTransform",
            description.empty() ? "Transform entity" : std::move(description),
            m_before, m_preview, std::move(writer));
        const auto status = m_history->Apply(std::move(command));
        if (status == Scene::SceneChangeStatus::Applied)
        {
            (void)PublishPreview(nullptr);
            Reset();
        }
        return status;
    }

    bool TransformGizmoController::Cancel() noexcept
    {
        if (!m_active)
            return false;
        const bool cleared = PublishPreview(nullptr);
        Reset();
        return cleared;
    }

    bool TransformGizmoController::AffectsAxis(TransformGizmoAxis axis,
        std::size_t component) noexcept
    {
        switch (axis)
        {
        case TransformGizmoAxis::X: return component == 0;
        case TransformGizmoAxis::Y: return component == 1;
        case TransformGizmoAxis::Z: return component == 2;
        case TransformGizmoAxis::XY: return component < 2;
        case TransformGizmoAxis::XZ: return component != 1;
        case TransformGizmoAxis::YZ: return component > 0;
        case TransformGizmoAxis::XYZ: return component < 3;
        default: return false;
        }
    }

    bool TransformGizmoController::IsFinite(const TransformGizmoDelta& delta) noexcept
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            if (!std::isfinite(delta.translation[i])
                || !std::isfinite(delta.rotationRadians[i])
                || !std::isfinite(delta.scaleFactors[i]))
                return false;
        }
        return true;
    }

    bool TransformGizmoController::PublishPreview(
        const Transform::TransformComponent* value) noexcept
    {
        if (!m_previewSink)
            return true;
        try
        {
            return m_previewSink(m_target, value);
        }
        catch (...)
        {
            return false;
        }
    }

    void TransformGizmoController::Reset() noexcept
    {
        m_target = {};
        m_before = {};
        m_preview = {};
        m_active = false;
    }
}
