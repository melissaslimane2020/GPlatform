#pragma once
#include "GPlatform/Scene/Scene.hpp"
#include <filesystem>

namespace GPlatform::Scene
{
    class SceneSerializer final
    {
    public:
        [[nodiscard]] static bool Save(const Scene& scene, const std::filesystem::path& path);
        [[nodiscard]] static bool Load(Scene& scene, const std::filesystem::path& path);
    };
}
