#pragma once
#include "GPlatform/Renderer/RenderItem.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace GPlatform::Project { struct MeshAsset; struct MaterialDefinition; struct TextureAsset; }

namespace GPlatform::Renderer
{
    // Uses the caller's current EGL context and framebuffer. All methods that touch
    // GL must be called on the context-owning thread.
    class GLESSceneRenderer final
    {
    public:
        GLESSceneRenderer() noexcept;
        ~GLESSceneRenderer();
        GLESSceneRenderer(const GLESSceneRenderer&) = delete;
        GLESSceneRenderer& operator=(const GLESSceneRenderer&) = delete;

        [[nodiscard]] bool Initialize() noexcept;
        [[nodiscard]] bool IsInitialized() const noexcept;
        [[nodiscard]] bool SetMeshAsset(const std::string&, std::shared_ptr<const Project::MeshAsset>) noexcept;
        [[nodiscard]] bool SetMaterialAsset(const std::string&, std::shared_ptr<const Project::MaterialDefinition>) noexcept;
        [[nodiscard]] bool SetTextureAsset(const std::string&, std::shared_ptr<const Project::TextureAsset>) noexcept;
        void RemoveMeshAsset(const std::string&) noexcept;
        void RemoveMaterialAsset(const std::string&) noexcept;
        void RemoveTextureAsset(const std::string&) noexcept;
        void ClearAssets() noexcept;

        // Input matrices retain the engine's DirectX-compatible row-major layout.
        [[nodiscard]] bool RenderBatch(const RenderItemBatch&,
            const std::array<float, 16>& viewMatrix,
            const std::array<float, 16>& projectionMatrix,
            std::uint32_t viewportWidth, std::uint32_t viewportHeight,
            bool clearColor = false, bool clearDepth = true) noexcept;

        void Shutdown() noexcept;
        [[nodiscard]] std::string LastError() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
