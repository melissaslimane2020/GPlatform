#pragma once
#include "GPlatform/Renderer/RenderItem.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Renderer
{
    // Stable CPU upload layouts. Asset adapters below copy the Level 2 asset payload
    // into these backend-owned values, avoiding a dependency on AssetPipeline internals.
    struct GLESVertex final { float position[3]{}; float normal[3]{}; float texcoord[2]{}; };
    struct GLESSubmeshRange final { std::uint32_t firstIndex=0; std::uint32_t indexCount=0; };

    class GLESSceneRenderer final
    {
    public:
        GLESSceneRenderer() noexcept;
        ~GLESSceneRenderer();
        GLESSceneRenderer(const GLESSceneRenderer&) = delete;
        GLESSceneRenderer& operator=(const GLESSceneRenderer&) = delete;

        [[nodiscard]] bool Initialize() noexcept;
        [[nodiscard]] bool IsInitialized() const noexcept;

        template<class MeshAssetT>
        [[nodiscard]] bool SetMeshAsset(const std::string& id,
            const std::shared_ptr<MeshAssetT>& asset) noexcept
        {
            if(!asset) return false;
            try {
                std::vector<GLESVertex> vertices;
                vertices.reserve(asset->vertices.size());
                for(const auto& source:asset->vertices) {
                    GLESVertex v{};
                    for(int i=0;i<3;++i){v.position[i]=source.position[i];v.normal[i]=source.normal[i];}
                    for(int i=0;i<2;++i)v.texcoord[i]=source.texcoord[i];
                    vertices.push_back(v);
                }
                std::vector<GLESSubmeshRange> ranges;
                ranges.reserve(asset->materialRanges.size());
                for(const auto& r:asset->materialRanges) ranges.push_back({r.firstIndex,r.indexCount});
                return SetMeshData(id,std::move(vertices),asset->indices,std::move(ranges));
            } catch(...) { return false; }
        }

        template<class TextureAssetT>
        [[nodiscard]] bool SetTextureAsset(const std::string& id,
            const std::shared_ptr<TextureAssetT>& asset) noexcept
        {
            if(!asset) return false;
            try { return SetTextureData(id,asset->width,asset->height,asset->rgba8); }
            catch(...) { return false; }
        }

        template<class MaterialAssetT>
        [[nodiscard]] bool SetMaterialAsset(const std::string& id,
            const std::shared_ptr<MaterialAssetT>& asset) noexcept
        {
            if(!asset||id.empty()) return false;
            for(float channel:asset->diffuseColor)
                if(!std::isfinite(channel)||channel<0.0f||channel>1.0f) return false;
            if(!std::isfinite(asset->opacity)||asset->opacity<0.0f||asset->opacity>1.0f) return false;
            try {
                const std::string embeddedGuid=id+".__embedded_diffuse";
                std::string textureGuid=asset->diffuseTextureAssetId;
                if(asset->embeddedDiffuseTexture) {
                    textureGuid=embeddedGuid;
                    if(!SetTextureAsset(textureGuid,asset->embeddedDiffuseTexture)) return false;
                }
                const bool updated=SetMaterialData(id,
                    {asset->diffuseColor[0],asset->diffuseColor[1],asset->diffuseColor[2],asset->opacity},
                    std::move(textureGuid));
                if(updated&&!asset->embeddedDiffuseTexture) RemoveTextureAsset(embeddedGuid);
                return updated;
            } catch(...) { return false; }
        }

        void RemoveMeshAsset(const std::string&) noexcept;
        void RemoveMaterialAsset(const std::string&) noexcept;
        void RemoveTextureAsset(const std::string&) noexcept;
        void ClearAssets() noexcept;

        // Uses the current EGL context and framebuffer. Matrices use the engine's
        // row-major convention; GLES shader uniforms are uploaded column-major.
        [[nodiscard]] bool RenderBatch(const RenderItemBatch&,
            const std::array<float,16>& viewMatrix,
            const std::array<float,16>& projectionMatrix,
            std::uint32_t viewportWidth,std::uint32_t viewportHeight,
            bool clearColor=false,bool clearDepth=true) noexcept;

        void Shutdown() noexcept;
        [[nodiscard]] std::string LastError() const;

    private:
        [[nodiscard]] bool SetMeshData(const std::string&,std::vector<GLESVertex>,
            std::vector<std::uint32_t>,std::vector<GLESSubmeshRange>) noexcept;
        [[nodiscard]] bool SetTextureData(const std::string&,std::uint32_t,std::uint32_t,
            const std::vector<std::uint8_t>&) noexcept;
        [[nodiscard]] bool SetMaterialData(const std::string&,std::array<float,4>,std::string) noexcept;
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
