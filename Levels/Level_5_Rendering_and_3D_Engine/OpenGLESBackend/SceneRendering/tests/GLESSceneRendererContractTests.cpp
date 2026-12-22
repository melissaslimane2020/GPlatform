#include "GPlatform/Renderer/GLESSceneRenderer.hpp"
#include <array>
#include <iostream>
#include <limits>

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
    if (renderer.SetMeshAsset("",{})) return 5;
    if (renderer.SetTextureAsset("",{})) return 6;
    if (renderer.SetMaterialAsset("",{})) return 7;
    renderer.Shutdown();
    if (renderer.IsInitialized()) return 8;
    std::cout << "OpenGL ES scene renderer contract tests passed.\n";
    return 0;
}
