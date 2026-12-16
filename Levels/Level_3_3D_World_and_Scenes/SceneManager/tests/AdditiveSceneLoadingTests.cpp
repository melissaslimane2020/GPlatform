#include "GPlatform/Scene/AdditiveSceneManager.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
    using namespace GPlatform::Scene;
    struct AdditiveTestComponent { int value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    std::filesystem::path MakeFixture(const std::wstring& name, const std::string& entityName,
        EntityId& entityId, EntityId parentId = 0)
    {
        Scene scene;
        scene.id = "additive-fixture-" + std::to_string(std::hash<std::wstring>{}(name));
        scene.name = name;
        entityId = scene.world.CreateEntity(entityName);
        if (parentId != 0) (void)scene.world.SetParent(entityId, parentId);
        const auto path = std::filesystem::temp_directory_path() /
            (scene.id + ".gscene");
        if (!SceneSerializer::Save(scene, path))
            throw std::runtime_error("Could not save additive scene fixture.");
        return path;
    }

    void TestAdditiveCompositionAndSelectiveUnload()
    {
        SceneManager scenes;
        auto& base = scenes.NewScene(L"Base");
        const EntityId baseEntity = base.world.CreateEntity("Base Entity");

        Scene first;
        first.id = "additive-first";
        first.name = L"First Overlay";
        const EntityId firstRoot = first.world.CreateEntity("First Root");
        const EntityId firstChild = first.world.CreateEntity("First Child");
        first.world.AddComponent<AdditiveTestComponent>(firstChild, AdditiveTestComponent{11});
        Require(first.world.SetParent(firstChild, firstRoot), "Could not build source hierarchy.");

        Scene second;
        second.id = "additive-second";
        second.name = L"Second Overlay";
        const EntityId secondEntity = second.world.CreateEntity("Second Entity");

        AdditiveSceneManager additive(scenes);
        std::string error;
        Require(additive.AddScene(std::move(first), {}, &error), error.c_str());
        Require(additive.AddScene(std::move(second), {}, &error), error.c_str());
        Require(additive.LayerCount() == 2 && additive.EntityCount() == 3,
            "Both additive layers were not composed.");
        Require(base.world.EntityCount() == 4, "Merged entities are missing from the base world.");

        const auto firstLayer = additive.ListScenes();
        Require(firstLayer.size() == 2, "Additive scene listing is incomplete.");
        EntityId mergedRoot = 0, mergedChild = 0;
        Require(additive.ResolveEntityId("additive-first", firstRoot, mergedRoot) &&
                additive.ResolveEntityId("additive-first", firstChild, mergedChild),
            "Source entity IDs could not be resolved after composition.");
        Require(base.world.GetParent(mergedChild) == mergedRoot,
            "The additive scene's parent/child hierarchy was not reconstructed.");
        const auto* copiedComponent = base.world.GetComponent<AdditiveTestComponent>(mergedChild);
        Require(copiedComponent && copiedComponent->value == 11,
            "Additive component data was not copied into the composed world.");
        Require(additive.RemoveScene("additive-first", &error), error.c_str());
        Require(!additive.Contains("additive-first") && additive.Contains("additive-second"),
            "Selective unload removed the wrong layer.");
        Require(base.world.EntityCount() == 2 && base.world.FindEntity(baseEntity),
            "Selective unload damaged the base scene or retained removed entities.");
        Require(additive.RemoveScene("additive-second", &error), error.c_str());
        Require(base.world.EntityCount() == 1 && base.world.FindEntity(baseEntity),
            "Removing the final additive layer damaged the base scene.");
        (void)firstRoot;
        (void)firstChild;
        (void)secondEntity;
    }

    void TestConcurrentAsyncAdditiveLoads()
    {
        using namespace GPlatform::Core;
        EntityId firstEntity = 0;
        EntityId secondEntity = 0;
        const auto firstPath = MakeFixture(L"Async One", "Async One Entity", firstEntity);
        const auto secondPath = MakeFixture(L"Async Two", "Async Two Entity", secondEntity);

        SceneManager scenes;
        auto& base = scenes.NewScene(L"Async Base");
        const EntityId baseEntity = base.world.CreateEntity("Base");
        AdditiveSceneManager additive(scenes);
        JobSystem jobs;
        Require(jobs.Start(2), "Could not start additive scene worker pool.");

        {
            AsyncAdditiveSceneLoader loader(jobs);
            const auto firstRequest = loader.Request(firstPath);
            const auto secondRequest = loader.Request(secondPath);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            AdditiveLoadStatus firstStatus, secondStatus;
            while (std::chrono::steady_clock::now() < deadline)
            {
                Require(loader.GetStatus(firstRequest, firstStatus), "First request disappeared.");
                Require(loader.GetStatus(secondRequest, secondStatus), "Second request disappeared.");
                if ((firstStatus.state == AdditiveLoadState::ReadyToCommit ||
                     firstStatus.state == AdditiveLoadState::Failed) &&
                    (secondStatus.state == AdditiveLoadState::ReadyToCommit ||
                     secondStatus.state == AdditiveLoadState::Failed)) break;
                std::this_thread::yield();
            }
            Require(firstStatus.state == AdditiveLoadState::ReadyToCommit &&
                    secondStatus.state == AdditiveLoadState::ReadyToCommit,
                "Both scene files were not prepared concurrently.");
            Require(loader.Pump(additive, 2) == 2, "Owner-thread pump did not merge both scenes.");
            Require(additive.LayerCount() == 2 && scenes.GetCurrentScene()->world.EntityCount() == 3,
                "Concurrent additive load did not preserve the base and both overlays.");
            Require(loader.GetStatus(firstRequest, firstStatus) &&
                    firstStatus.state == AdditiveLoadState::Loaded && firstStatus.progress == 1.0f,
                "First additive request did not complete.");
            Require(loader.GetStatus(secondRequest, secondStatus) &&
                    secondStatus.state == AdditiveLoadState::Loaded && secondStatus.progress == 1.0f,
                "Second additive request did not complete.");
            Require(loader.PendingCount() == 0, "Completed additive requests remain pending.");
            Require(additive.RemoveScene("additive-fixture-" +
                std::to_string(std::hash<std::wstring>{}(L"Async One")), nullptr),
                "Could not unload first asynchronously loaded scene.");
            Require(additive.LayerCount() == 1 && scenes.GetCurrentScene()->world.FindEntity(baseEntity),
                "Unloading one async layer affected the other layer or base scene.");
            Require(loader.Forget(firstRequest) && loader.Forget(secondRequest),
                "Completed additive requests could not be released.");
        }

        (void)jobs.Shutdown();
        std::error_code ignored;
        std::filesystem::remove(firstPath, ignored);
        std::filesystem::remove(secondPath, ignored);
        (void)firstEntity;
        (void)secondEntity;
    }

    void TestBaseReplacementInvalidatesLayerBookkeeping()
    {
        SceneManager scenes;
        auto& base = scenes.NewScene(L"Original Base");
        Scene overlay;
        overlay.id = "base-replacement-overlay";
        overlay.world.CreateEntity("Overlay Entity");
        AdditiveSceneManager additive(scenes);
        Require(additive.AddScene(std::move(overlay)), "Could not add overlay to original base.");
        Require(additive.LayerCount() == 1, "Overlay was not tracked.");

        (void)scenes.NewScene(L"Replacement Base");
        Require(additive.LayerCount() == 0,
            "Additive bookkeeping retained entity IDs from a replaced base world.");
        Require(scenes.GetCurrentScene()->world.EntityCount() == 0,
            "Base replacement unexpectedly inherited old additive entities.");
        (void)base;
    }
}

int main()
{
    try
    {
        TestAdditiveCompositionAndSelectiveUnload();
        TestConcurrentAsyncAdditiveLoads();
        TestBaseReplacementInvalidatesLayerBookkeeping();
        std::cout << "All additive scene loading tests passed.\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Additive scene loading test failure: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
