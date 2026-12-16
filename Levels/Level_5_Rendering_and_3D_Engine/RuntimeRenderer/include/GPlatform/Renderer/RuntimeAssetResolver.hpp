#pragma once

#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Runtime/GameRuntime.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_set>

namespace GPlatform::Renderer
{
    // Resolves scene ModelComponent GUIDs and owns the lifetime of their GPU cache entries.
    class RuntimeAssetResolver final
    {
    public:
        [[nodiscard]] bool Synchronize(Runtime::GameRuntime& runtime,
            const Scene::Scene* scene, D3D11SceneRenderer& renderer) noexcept;
        void Reset(D3D11SceneRenderer& renderer) noexcept;

    private:
        std::filesystem::path m_projectRoot;
        std::uint64_t m_runtimeRevision = 0;
        std::unordered_set<std::string> m_loadedGuids;
        std::unordered_set<std::string> m_failedGuids;
        std::unordered_set<std::string> m_loadedMaterials, m_failedMaterials;
        std::unordered_set<std::string> m_loadedTextures, m_failedTextures;
    };
}
