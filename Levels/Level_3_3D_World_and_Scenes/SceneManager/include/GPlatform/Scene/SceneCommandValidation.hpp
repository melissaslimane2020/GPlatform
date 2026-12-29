#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <limits>
#include <string_view>

namespace GPlatform::Scene
{
    struct SceneCommandValidationResult
    {
        std::vector<SceneCommandDiagnostic> diagnostics;
        [[nodiscard]] bool Succeeded() const noexcept { return diagnostics.empty(); }
    };

    // Performs a side-effect-free preflight over the complete command batch.
    // The processor must not execute any command unless this result succeeds.
    class SceneCommandValidator final
    {
    public:
        static constexpr std::size_t MaximumCommands = 256;
        static constexpr std::size_t MaximumEntityNameLength = 128;
        static constexpr float MaximumPositionMagnitude = 1000000.0f;
        static constexpr float MaximumRotationMagnitude = 1000000.0f;
        static constexpr float MaximumScaleMagnitude = 10000.0f;

        [[nodiscard]] static SceneCommandValidationResult Validate(
            const std::vector<SceneCommand>& commands,
            const Scene& scene,
            EntityId selectedEntity)
        {
            SceneCommandValidationResult result;
            const auto add = [&result](const SceneCommand& command, const std::wstring& message)
            {
                result.diagnostics.push_back({command.line, command.column, message});
            };

            if (commands.empty())
            {
                result.diagnostics.push_back({1, 1, L"No executable commands were supplied."});
                return result;
            }
            if (commands.size() > MaximumCommands)
            {
                result.diagnostics.push_back({commands[MaximumCommands].line,
                    commands[MaximumCommands].column, L"Command batch exceeds the 256-command safety limit."});
                return result;
            }

            EntityId activeEntity = selectedEntity;
            bool hasActiveEntity = activeEntity != 0 && scene.world.FindEntity(activeEntity) != nullptr;
            TransformComponent simulated{};
            bool hasTransform = false;
            if (hasActiveEntity)
            {
                const auto* current = scene.world.GetComponent<TransformComponent>(activeEntity);
                hasTransform = current != nullptr;
                if (current) simulated = *current;
            }

            for (const auto& command : commands)
            {
                if (command.kind == SceneCommandKind::CreateEntity)
                {
                    if (!ValidateName(command.text))
                    {
                        add(command, L"Entity name must contain 1-128 non-control characters and cannot be whitespace only.");
                        continue;
                    }
                    // World::CreateEntity creates a TransformComponent. Model that
                    // state here so subsequent commands can be checked pre-execution.
                    hasActiveEntity = true;
                    hasTransform = true;
                    simulated = TransformComponent{};
                    continue;
                }

                if (!hasActiveEntity)
                {
                    add(command, L"This command requires a live selected entity. Create one first or select an existing entity.");
                    continue;
                }

                if (command.kind == SceneCommandKind::RenameEntity)
                {
                    if (!ValidateName(command.text))
                        add(command, L"Entity name must contain 1-128 non-control characters and cannot be whitespace only.");
                    continue;
                }

                if (!hasTransform)
                {
                    add(command, L"The selected entity has no Transform component; this operation cannot be applied.");
                    continue;
                }

                if (command.kind == SceneCommandKind::ResetTransform)
                {
                    simulated = TransformComponent{};
                    continue;
                }

                float* destination = nullptr;
                float limit = MaximumPositionMagnitude;
                bool scale = false;
                switch (command.kind)
                {
                case SceneCommandKind::SetPosition:
                case SceneCommandKind::Translate:
                    destination = simulated.position;
                    limit = MaximumPositionMagnitude;
                    break;
                case SceneCommandKind::SetRotation:
                    destination = simulated.rotation;
                    limit = MaximumRotationMagnitude;
                    break;
                case SceneCommandKind::SetScale:
                    destination = simulated.scale;
                    limit = MaximumScaleMagnitude;
                    scale = true;
                    break;
                default:
                    add(command, L"Unsupported command kind; execution is blocked.");
                    continue;
                }

                for (int axis = 0; axis < 3; ++axis)
                {
                    if (!command.specified[axis]) continue;
                    const float value = command.kind == SceneCommandKind::Translate
                        ? destination[axis] + command.values[axis]
                        : command.values[axis];
                    if (!std::isfinite(command.values[axis]) || !std::isfinite(value))
                    {
                        add(command, L"Command contains a non-finite value or produces numeric overflow.");
                        break;
                    }
                    if (scale && value <= 0.0f)
                    {
                        add(command, L"Scale components must be greater than zero; use a positive scale factor.");
                        break;
                    }
                    if (std::abs(value) > limit)
                    {
                        add(command, scale
                            ? L"Scale components cannot exceed 10000."
                            : command.kind == SceneCommandKind::SetRotation
                                ? L"Rotation magnitude cannot exceed 1000000 radians."
                                : L"Position magnitude cannot exceed 1000000 world units.");
                        break;
                    }
                    destination[axis] = value;
                }
            }
            return result;
        }

    private:
        [[nodiscard]] static bool ValidateName(std::wstring_view name) noexcept
        {
            if (name.empty() || name.size() > MaximumEntityNameLength) return false;
            bool hasVisibleCharacter = false;
            for (const wchar_t character : name)
            {
                if (std::iswcntrl(character)) return false;
                if (!std::iswspace(character)) hasVisibleCharacter = true;
            }
            return hasVisibleCharacter;
        }
    };
}
