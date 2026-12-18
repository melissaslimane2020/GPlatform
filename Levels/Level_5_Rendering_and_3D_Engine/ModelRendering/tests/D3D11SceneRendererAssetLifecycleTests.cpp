#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"

#include <Windows.h>
#include <DirectXMath.h>

#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

using namespace GPlatform;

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
    TestConcurrentAssetReplacementAndSceneLifecycle();
    return 0;
}
