#include "GPlatform/Renderer/GLESSceneRenderer.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{
    struct MeshFixture
    {
        struct Vertex { float position[3]{}; float normal[3]{}; float texcoord[2]{}; };
        struct Range { std::uint32_t firstIndex=0; std::uint32_t indexCount=0; std::string materialName; };
        std::vector<Vertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<Range> materialRanges;
    };
    struct TextureFixture
    {
        std::uint32_t width=0,height=0;
        std::vector<std::uint8_t> rgba8;
    };
    struct MaterialFixture
    {
        std::array<float,3> diffuseColor{1,1,1};
        float opacity=1.0f;
        std::string diffuseTextureAssetId;
        std::shared_ptr<TextureFixture> embeddedDiffuseTexture;
    };
}

int main()
{
    using namespace GPlatform::Renderer;
    GLESSceneRenderer renderer;
    if (renderer.IsInitialized()) return 1;

    const std::array<float,16> identity{
        1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    RenderItemBatch empty;
    if (renderer.RenderBatch(empty,identity,identity,640,480)) return 2;
    if (renderer.RenderBatch(empty,identity,identity,0,480)) return 3;
    auto invalid=identity;
    invalid[0]=std::numeric_limits<float>::infinity();
    if (renderer.RenderBatch(empty,invalid,identity,640,480)) return 4;

    if (renderer.SetMeshAsset("",std::shared_ptr<const MeshFixture>{})) return 5;
    if (renderer.SetTextureAsset("",std::shared_ptr<const TextureFixture>{})) return 6;
    if (renderer.SetMaterialAsset("",std::shared_ptr<const MaterialFixture>{})) return 7;

    renderer.Shutdown();
    if (renderer.IsInitialized()) return 8;
    std::cout << "OpenGL ES scene renderer contract tests passed.\n";
    return 0;
}
