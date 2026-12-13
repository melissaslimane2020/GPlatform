#pragma once

#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include <cstddef>
#include <string>

namespace GPlatform::Scene
{
    struct SceneCommandReport
    {
        std::size_t appliedCommands = 0;
        std::size_t rejectedCommands = 0;
        EntityId selectedEntity = 0;
        std::wstring summary;
    };

    class SceneCommandProcessor final
    {
    public:
        [[nodiscard]] static SceneCommandReport Apply(
            const std::wstring& instructions,
            Scene& scene,
            EntityId selectedEntity,
            Core::LinearArena* scratchMemory = nullptr);
    };
}
