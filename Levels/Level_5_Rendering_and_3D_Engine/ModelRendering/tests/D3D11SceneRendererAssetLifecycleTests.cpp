#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Renderer/SceneRenderer.hpp"
#include "GPlatform/Renderer/SkinningPass.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"
#include "TestFixtures/DebugCubeMesh.hpp"

#include <Windows.h>
#include <DirectXMath.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cassert>
#include <cstdint>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace GPlatform;

static_assert(std::is_base_of_v<Renderer::SceneRenderer, Renderer::D3D11SceneRenderer>);

namespace GPlatform::Renderer
{
    struct D3D11SceneRendererTestAccess
    {
        struct VertexProbe { float position[3]; float color[3]; float normal[3]; float tangent[4]; float texcoord[2]; };

        static bool ReadFirstVertex(ID3D11Buffer* source, D3D11RenderCore& core,
            std::array<float, 3>& position) noexcept
        {
            if (!source || !core.Device() || !core.Context()) return false;
            D3D11_BUFFER_DESC stagingDescription{};
            stagingDescription.ByteWidth = sizeof(VertexProbe);
            stagingDescription.Usage = D3D11_USAGE_STAGING;
            stagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
            if (FAILED(core.Device()->CreateBuffer(&stagingDescription, nullptr, &staging))) return false;
            const D3D11_BOX firstVertex{0, 0, 0, sizeof(VertexProbe), 1, 1};
            core.Context()->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &firstVertex);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(core.Context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
            const auto* vertex = static_cast<const VertexProbe*>(mapped.pData);
            position = {vertex->position[0], vertex->position[1], vertex->position[2]};
            core.Context()->Unmap(staging.Get(), 0);
            return true;
        }

        static bool ReadPreviewFirstVertex(D3D11SceneRenderer& renderer, D3D11RenderCore& core,
            std::array<float, 3>& position) noexcept
        {
            return ReadFirstVertex(renderer.m_previewVertexBuffer.Get(), core, position);
        }

        static bool ReadModelFirstVertex(D3D11SceneRenderer& renderer, D3D11RenderCore& core,
            const std::string& id, std::array<float, 3>& position) noexcept
        {
            const auto model = renderer.m_gpuModels.find(id);
            return model != renderer.m_gpuModels.end() &&
                ReadFirstVertex(model->second.vertexBuffer.Get(), core, position);
        }

        static bool ReadSkinningState(D3D11SceneRenderer& renderer, const std::string& id,
            bool& gpuEnabled, std::array<float, 16>& palette) noexcept
        {
            const auto model = renderer.m_gpuModels.find(id);
            if (model == renderer.m_gpuModels.end() || model->second.bonePalette.empty()) return false;
            gpuEnabled = model->second.gpuSkinningEnabled;
            palette = model->second.bonePalette.front();
            return true;
        }

        static bool ReadModelFirstVertexFrame(D3D11SceneRenderer& renderer, D3D11RenderCore& core,
            const std::string& id, std::array<float, 3>& normal, std::array<float, 4>& tangent) noexcept
        {
            const auto model = renderer.m_gpuModels.find(id);
            if (model == renderer.m_gpuModels.end() || !model->second.vertexBuffer ||
                !core.Device() || !core.Context()) return false;
            D3D11_BUFFER_DESC stagingDescription{};
            stagingDescription.ByteWidth = sizeof(VertexProbe);
            stagingDescription.Usage = D3D11_USAGE_STAGING;
            stagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
            if (FAILED(core.Device()->CreateBuffer(&stagingDescription, nullptr, &staging))) return false;
            const D3D11_BOX firstVertex{0, 0, 0, sizeof(VertexProbe), 1, 1};
            core.Context()->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0,
                model->second.vertexBuffer.Get(), 0, &firstVertex);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(core.Context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
            const auto* vertex = static_cast<const VertexProbe*>(mapped.pData);
            normal = {vertex->normal[0], vertex->normal[1], vertex->normal[2]};
            tangent = {vertex->tangent[0], vertex->tangent[1], vertex->tangent[2], vertex->tangent[3]};
            core.Context()->Unmap(staging.Get(), 0);
            return true;
        }

    };
}

namespace
{
    Project::MeshAsset MakeMesh(const float offset)
    {
        Project::MeshAsset mesh;
        mesh.vertices = {
            {{-0.5f + offset, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
            {{ 0.5f + offset, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
            {{ offset, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.5f, 0.0f}}
        };
        mesh.indices = {0, 1, 2};
        mesh.materialRanges.push_back({0, 3, "surface"});
        Project::MaterialDefinition embeddedMaterial;
        embeddedMaterial.name = "surface";
        embeddedMaterial.materialAssetId = "material";
        embeddedMaterial.diffuseTextureAssetId = "texture";
        mesh.materials.push_back(std::move(embeddedMaterial));
        return mesh;
    }

    std::shared_ptr<Project::MaterialDefinition> MakeMaterial(const float tint)
    {
        auto material = std::make_shared<Project::MaterialDefinition>();
        material->diffuseColor = {tint, 1.0f - tint * 0.5f, 0.8f};
        material->opacity = 1.0f;
        material->diffuseTextureAssetId = "texture";
        return material;
    }

    std::shared_ptr<Project::TextureAsset> MakeTexture(const std::uint8_t value)
    {
        auto texture = std::make_shared<Project::TextureAsset>();
        texture->width = 2;
        texture->height = 2;
        texture->rgba8.assign(16, value);
        for (std::size_t i = 3; i < texture->rgba8.size(); i += 4)
            texture->rgba8[i] = 255;
        return texture;
    }

    void TestGpuUploadPreservesAssetSpaceCoordinates()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11SceneRendererCoordinateWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);

        HWND window = CreateWindowExW(0, className, L"GPlatform mesh coordinate test",
            WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        Renderer::D3D11RenderCore core;
        assert(core.Initialize(window, 160, 120));
        Renderer::D3D11SceneRenderer renderer(core);
        assert(renderer.Initialize());

        // Exercise the backend-neutral contract through its abstract type.
        Renderer::SceneRenderer& sceneRenderer = renderer;
        Renderer::SceneRenderRequest request{};
        request.viewMatrix = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        request.projectionMatrix = request.viewMatrix;
        sceneRenderer.Render(request);

        auto mesh = std::make_shared<Project::MeshAsset>();
        mesh->vertices = {
            {{10.0f, -4.0f, 2.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
            {{14.0f, -4.0f, 2.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
            {{10.0f,  2.0f, 8.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}}
        };
        mesh->indices = {0, 1, 2};

        assert(renderer.SetModelAsset("non-unit-model", mesh));
        assert(renderer.SetPreviewMesh(mesh));

        // Debug primitives are explicit test fixtures and enter the renderer
        // through the same registered-mesh path as imported production assets.
        const auto debugCube = Renderer::TestFixtures::MakeDebugCubeMesh();
        assert(renderer.SetModelAsset("debug-cube-fixture", debugCube));
        std::array<float, 3> debugCubePosition{};
        assert(Renderer::D3D11SceneRendererTestAccess::ReadModelFirstVertex(
            renderer, core, "debug-cube-fixture", debugCubePosition));
        constexpr float expectedCubePosition[]{-1.0f, -1.0f, -1.0f};
        for (std::size_t axis = 0; axis < 3; ++axis)
            assert(std::abs(debugCubePosition[axis] - expectedCubePosition[axis]) < 1.0e-5f);

        std::array<float, 3> runtimePosition{};
        std::array<float, 3> previewPosition{};
        assert(Renderer::D3D11SceneRendererTestAccess::ReadModelFirstVertex(
            renderer, core, "non-unit-model", runtimePosition));
        assert(Renderer::D3D11SceneRendererTestAccess::ReadPreviewFirstVertex(
            renderer, core, previewPosition));
        constexpr float expected[]{10.0f, -4.0f, 2.0f};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            assert(std::abs(runtimePosition[axis] - expected[axis]) < 1.0e-5f);
            assert(std::abs(previewPosition[axis] - expected[axis]) < 1.0e-5f);
        }

        // Normal remains a direction and the missing source tangent is generated
        // from triangle positions/UVs before the vertex buffer is uploaded.
        std::array<float, 3> uploadedNormal{};
        std::array<float, 4> uploadedTangent{};
        assert(Renderer::D3D11SceneRendererTestAccess::ReadModelFirstVertexFrame(
            renderer, core, "non-unit-model", uploadedNormal, uploadedTangent));
        constexpr float expectedNormal[]{0.0f, 0.0f, 1.0f};
        constexpr float expectedTangent[]{1.0f, 0.0f, 0.0f};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            assert(std::abs(uploadedNormal[axis] - expectedNormal[axis]) < 1.0e-5f);
            assert(std::abs(uploadedTangent[axis] - expectedTangent[axis]) < 1.0e-5f);
        }
        assert(std::abs(std::abs(uploadedTangent[3]) - 1.0f) < 1.0e-5f);

        renderer.Shutdown();
        core.Shutdown();
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }

    void TestGpuSkinningAndCpuFallbackPose()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11SkinningPoseWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
        HWND window = CreateWindowExW(0, className, L"GPlatform skinning pose",
            WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        Renderer::D3D11RenderCore core;
        assert(core.Initialize(window, 160, 120));
        Renderer::D3D11SceneRenderer renderer(core);
        assert(renderer.Initialize());
        assert(renderer.SetModelAsset("skinned-pose",
            std::make_shared<Project::MeshAsset>(MakeMesh(0.0f))));

        const auto identity = [] {
            return std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0,
                0, 0, 1, 0, 0, 0, 0, 1};
        };
        std::vector<Renderer::SkinningInfluence> influences(3);
        for (auto& influence : influences)
        {
            influence.joints = {0, 0, 0, 0};
            influence.weights = {1.0f, 0.0f, 0.0f, 0.0f};
        }
        std::vector<std::array<float, 16>> inverseBind{identity()};
        auto joint = identity();
        joint[12] = 1.25f;
        std::vector<std::array<float, 16>> pose{joint};
        assert(renderer.SetSkinningData("skinned-pose", influences, inverseBind, pose));

        bool gpuEnabled = false;
        std::array<float, 16> palette{};
        assert(Renderer::D3D11SceneRendererTestAccess::ReadSkinningState(
            renderer, "skinned-pose", gpuEnabled, palette));
        assert(gpuEnabled && std::abs(palette[12] - 1.25f) < 1.0e-5f);

        joint[12] = 2.0f;
        pose[0] = joint;
        assert(renderer.SetSkinningPose("skinned-pose", pose));
        assert(Renderer::D3D11SceneRendererTestAccess::ReadSkinningState(
            renderer, "skinned-pose", gpuEnabled, palette));
        assert(gpuEnabled && std::abs(palette[12] - 2.0f) < 1.0e-5f);

        Scene::Scene animatedScene;
        const auto animatedEntity = animatedScene.world.CreateEntity("skinned model");
        animatedScene.world.AddComponent<Scene::TransformComponent>(animatedEntity);
        animatedScene.world.AddComponent<Scene::ModelComponent>(
            animatedEntity, Scene::ModelComponent{"skinned-pose", {}});
        const float clearColor[]{0.02f, 0.03f, 0.04f, 1.0f};
        assert(core.BeginFrame(clearColor));
        renderer.RenderScene(&animatedScene, DirectX::XMMatrixIdentity(),
            DirectX::XMMatrixIdentity(), false, 0.0f);
        core.Present(false);

        // A 65-joint rig exceeds the D3D11 b2 palette budget. It must be
        // CPU-deformed without truncating the pose or reading beyond the palette.
        std::vector<std::array<float, 16>> largeInverse(65, identity());
        std::vector<std::array<float, 16>> largePose(65, identity());
        largePose[0][12] = 3.0f;
        assert(renderer.SetSkinningData("skinned-pose", influences, largeInverse, largePose));
        assert(Renderer::D3D11SceneRendererTestAccess::ReadSkinningState(
            renderer, "skinned-pose", gpuEnabled, palette));
        assert(!gpuEnabled);
        std::array<float, 3> deformedPosition{};
        assert(Renderer::D3D11SceneRendererTestAccess::ReadModelFirstVertex(
            renderer, core, "skinned-pose", deformedPosition));
        assert(std::abs(deformedPosition[0] - 2.5f) < 1.0e-4f);

        auto invalidInfluences = influences;
        invalidInfluences[0].joints[0] = 65;
        assert(!renderer.SetSkinningData("skinned-pose", invalidInfluences, largeInverse, largePose));

        renderer.Shutdown();
        core.Shutdown();
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }

    void TestConcurrentAssetReplacementAndSceneLifecycle()
    {
        constexpr wchar_t className[] = L"GPlatformD3D11SceneRendererAssetLifecycleWindow";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = className;
        const ATOM atom = RegisterClassW(&windowClass);
        assert(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);

        HWND window = CreateWindowExW(0, className, L"GPlatform scene renderer lifecycle",
            WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, nullptr, nullptr,
            GetModuleHandleW(nullptr), nullptr);
        assert(window != nullptr);

        Renderer::D3D11RenderCore core;
        assert(core.Initialize(window, 160, 120));
        Renderer::D3D11SceneRenderer renderer(core);
        assert(renderer.Initialize());

        auto initialTexture = MakeTexture(64);
        auto initialMaterial = MakeMaterial(0.4f);
        auto initialMesh = std::make_shared<Project::MeshAsset>(MakeMesh(0.0f));
        assert(renderer.SetTextureAsset("texture", initialTexture));
        assert(renderer.SetMaterialAsset("material", initialMaterial));
        assert(renderer.SetModelAsset("model", initialMesh));

        // Failed reimports must leave the previously published GPU resources usable.
        auto malformedTexture = MakeTexture(12);
        malformedTexture->rgba8.pop_back();
        assert(!renderer.SetTextureAsset("texture", malformedTexture));
        auto malformedMesh = std::make_shared<Project::MeshAsset>(MakeMesh(0.0f));
        malformedMesh->indices[0] = 999;
        assert(!renderer.SetModelAsset("model", malformedMesh));

        Scene::Scene activeScene;
        const auto entity = activeScene.world.CreateEntity("changing render entity");
        activeScene.world.AddComponent<Scene::TransformComponent>(entity);
        activeScene.world.AddComponent<Scene::ModelComponent>(entity, Scene::ModelComponent{"model", {}});
        activeScene.world.AddComponent<Scene::MaterialComponent>(entity, Scene::MaterialComponent{"material", {}});
        activeScene.world.AddComponent<Scene::TextureComponent>(entity, Scene::TextureComponent{"texture", {}});

        std::atomic<bool> start{false};
        std::atomic<bool> workerSucceeded{true};
        std::thread assetProducer([&]
        {
            while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
            for (int iteration = 0; iteration < 160; ++iteration)
            {
                const float offset = static_cast<float>(iteration % 9) * 0.01f;
                if (!renderer.SetModelAsset("model", std::make_shared<Project::MeshAsset>(MakeMesh(offset))) ||
                    !renderer.SetMaterialAsset("material", MakeMaterial(static_cast<float>(iteration % 10) / 10.0f)) ||
                    !renderer.SetTextureAsset("texture", MakeTexture(static_cast<std::uint8_t>(iteration))))
                {
                    workerSucceeded.store(false, std::memory_order_release);
                    return;
                }

                if (iteration % 13 == 0)
                {
                    renderer.RemoveModelAsset("model");
                    renderer.RemoveMaterialAsset("material");
                    renderer.RemoveTextureAsset("texture");
                }
            }
        });

        const float clearColor[]{0.04f, 0.06f, 0.1f, 1.0f};
        const auto identity = DirectX::XMMatrixIdentity();
        start.store(true, std::memory_order_release);
        for (int frame = 0; frame < 220; ++frame)
        {
            assert(core.BeginFrame(clearColor));
            renderer.RenderScene(&activeScene, identity, identity, false, 0.0f);
            core.Present(false);

            // Scene membership and component lifetimes change between render
            // submissions while another thread replaces/releases GPU assets.
            if (frame % 17 == 0)
            {
                const auto transient = activeScene.world.CreateEntity("transient scene entity");
                activeScene.world.AddComponent<Scene::TransformComponent>(transient);
                activeScene.world.AddComponent<Scene::ModelComponent>(
                    transient, Scene::ModelComponent{"model", {}});
                activeScene.world.AddComponent<Scene::MaterialComponent>(
                    transient, Scene::MaterialComponent{"material", {}});
                activeScene.world.AddComponent<Scene::TextureComponent>(
                    transient, Scene::TextureComponent{"texture", {}});
                assert(activeScene.world.DestroyEntity(transient));
            }
            std::this_thread::yield();
        }
        assetProducer.join();
        assert(workerSucceeded.load(std::memory_order_acquire));

        // Exercise scene teardown before releasing the final asset references.
        assert(activeScene.world.DestroyEntity(entity));
        renderer.RemoveModelAsset("model");
        renderer.RemoveMaterialAsset("material");
        renderer.RemoveTextureAsset("texture");
        assert(core.BeginFrame(clearColor));
        renderer.RenderScene(&activeScene, identity, identity, false, 0.0f);
        core.Present(false);

        renderer.Shutdown();
        core.Shutdown();
        DestroyWindow(window);
        UnregisterClassW(className, GetModuleHandleW(nullptr));
    }
}

int main()
{
    TestGpuUploadPreservesAssetSpaceCoordinates();
    TestGpuSkinningAndCpuFallbackPose();
    TestConcurrentAssetReplacementAndSceneLifecycle();
    return 0;
}
