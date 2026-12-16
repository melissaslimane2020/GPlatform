#include "GPlatform/Runtime/GameRuntime.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <Windows.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    using namespace GPlatform;

    const auto root = std::filesystem::temp_directory_path() / L"GPlatformRuntimeApiTests";
    std::error_code error;
    std::filesystem::remove_all(root, error);

    Project::ProjectManager creator;
    const auto manifestPath = root / L"Sample.gproj";
    Require(creator.Create(manifestPath, L"Runtime API Test"));
    const auto assetPath = root / L"Assets" / L"runtime-data.bin";
    {
        std::ofstream asset(assetPath, std::ios::binary | std::ios::trunc);
        asset << "runtime asset bytes";
        Require(static_cast<bool>(asset));
    }

    Runtime::GameRuntime runtime;
    Input::InputSystem input;
    int stateChanges = 0;
    runtime.Events().Subscribe<Runtime::GameRuntimeStateChangedEvent>(
        [&](const Runtime::GameRuntimeStateChangedEvent&) { ++stateChanges; });
    int resourceLoadedEvents = 0;
    runtime.Events().Subscribe<Core::ResourceLoadedEvent>(
        [&](const Core::ResourceLoadedEvent&) { ++resourceLoadedEvents; });
    Require(runtime.GetState() == Runtime::GameRuntimeState::Uninitialized);
    Require(runtime.CanTransitionTo(Runtime::GameRuntimeState::Initializing));
    Require(!runtime.CanTransitionTo(Runtime::GameRuntimeState::Playing));
    Require(runtime.GetStateTransitionCount() == 0);
    Require(!runtime.Start(input));
    Require(runtime.GetStateTransitionCount() == 0);
    const auto configurationPath = root / L"runtime.cfg";
    Require(runtime.Initialize(configurationPath));
    Require(runtime.GetState() == Runtime::GameRuntimeState::Ready);
    Require(runtime.GetStateTransitionCount() == 2);
    Require(runtime.CanTransitionTo(Runtime::GameRuntimeState::Playing));
    runtime.Config().Set("runtime.test_value", "42");
    Require(runtime.Config().GetInt("runtime.test_value", 0) == 42);
    auto context = runtime.GetContext();
    Require(&context.configuration == &runtime.Config());
    Require(&context.events == &runtime.Events());
    Require(&context.resources == &runtime.Resources());
    Require(!runtime.LoadScene(root / L"missing.gscene"));
    Require(!runtime.GetLastError().empty());

    Require(runtime.LoadProject(manifestPath));
    Require(runtime.GetState() == Runtime::GameRuntimeState::SceneLoaded);
    Require(runtime.GetStateTransitionCount() == 3);
    Require(runtime.GetProject().IsOpen());
    Require(runtime.GetCurrentScene() != nullptr);
    Require(runtime.GetAssets().size() == 1);
    const auto assetBytes = runtime.LoadAssetBytes(runtime.GetAssets().front().id);
    Require(assetBytes && assetBytes->size() == sizeof("runtime asset bytes") - 1);
    Require(runtime.GetLoadedResourceCount() == 1);
    Require(resourceLoadedEvents == 1);

    Require(runtime.Start(input));
    Require(runtime.IsPlaying());
    Require(runtime.GetStateTransitionCount() == 4);
    Require(input.GetActiveContext() == Input::InputContext::Game);
    int renderCalls = 0;
    const auto tick = runtime.Tick(1.0 / 60.0, [&](double alpha)
    {
        Require(alpha >= 0.0 && alpha <= 1.0);
        ++renderCalls;
    });
    Require(tick.fixedSteps == 1);
    Require(renderCalls == 1);
    runtime.Stop();
    Require(runtime.GetState() == Runtime::GameRuntimeState::SceneLoaded);
    Require(runtime.GetStateTransitionCount() == 5);
    Require(input.GetActiveContext() == Input::InputContext::Editor);

    Scene::Scene editorScene;
    const auto editorEntity = editorScene.world.CreateEntity("Editor Authored");
    Require(runtime.Start(&editorScene, input));
    auto* runtimeScene = runtime.GetRuntimeScene();
    Require(runtimeScene != nullptr && runtimeScene != &editorScene);
    const auto runtimeOnlyEntity = runtimeScene->world.CreateEntity("Runtime Only");
    Require(editorScene.world.FindEntity(runtimeOnlyEntity) == nullptr);
    runtime.Stop();
    Require(editorScene.world.FindEntity(editorEntity) != nullptr);
    Require(editorScene.world.FindEntity(runtimeOnlyEntity) == nullptr);

    const auto standaloneScenePath = root / L"Standalone.gscene";
    Scene::Scene standaloneScene;
    standaloneScene.id = "standalone-runtime-api";
    standaloneScene.name = L"Standalone Runtime API";
    const auto standaloneEntity = standaloneScene.world.CreateEntity("Loaded Entity");
    Require(Scene::SceneSerializer::Save(standaloneScene, standaloneScenePath));
    Require(runtime.LoadScene(standaloneScenePath));
    Require(runtime.GetAssets().empty());
    Require(runtime.GetLoadedResourceCount() == 0);
    Require(runtime.GetCurrentScene()->world.FindEntity(standaloneEntity) != nullptr);
    Require(runtime.Start(input));
    runtime.Stop();

    runtime.Shutdown();
    Require(runtime.GetState() == Runtime::GameRuntimeState::Uninitialized);
    Require(runtime.GetCurrentScene() == nullptr);
    Require(stateChanges >= 8);
    Core::Configuration persisted;
    Require(persisted.Load(configurationPath));
    Require(persisted.GetInt("runtime.test_value", 0) == 42);
    Runtime::GameRuntime reloadedRuntime;
    Require(reloadedRuntime.Initialize(configurationPath));
    Require(reloadedRuntime.Config().GetInt("runtime.test_value", 0) == 42);
    reloadedRuntime.Shutdown();
    std::filesystem::remove_all(root, error);
    return 0;
}
