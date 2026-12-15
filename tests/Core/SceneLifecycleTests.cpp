#include "GPlatform/Scene/SceneManager.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
    using namespace GPlatform::Scene;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestCreateSaveReloadAndClose()
    {
        GPlatform::Core::EventBus events;
        std::vector<SceneLifecycleChangedEvent> transitions;
        int activated = 0;
        int saved = 0;
        int closed = 0;
        events.Subscribe<SceneLifecycleChangedEvent>(
            [&](const auto& event) { transitions.push_back(event); });
        events.Subscribe<SceneActivatedEvent>([&](const auto&) { ++activated; });
        events.Subscribe<SceneSavedEvent>([&](const auto&) { ++saved; });
        events.Subscribe<SceneClosedEvent>([&](const auto&) { ++closed; });

        SceneManager manager;
        manager.SetEventBus(&events);
        Require(manager.GetLifecycleState() == SceneLifecycleState::Empty,
            "Scene manager must begin Empty.");

        auto& scene = manager.NewScene(L"Lifecycle Test");
        Require(manager.GetLifecycleState() == SceneLifecycleState::Active,
            "NewScene did not activate the scene.");
        Require(!scene.id.empty() && manager.GetGeneration() == 1,
            "Scene identity or generation was not initialized.");

        const auto first = scene.world.CreateEntity("Persisted");
        scene.dirty = true;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.SceneLifecycle.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        Require(manager.SaveCurrentSceneAs(path), "Save As failed.");
        Require(!manager.HasUnsavedChanges() && manager.GetCurrentPath() == path,
            "Save As did not commit path and clean state.");
        Require(saved == 1, "SceneSavedEvent was not published.");

        const auto second = scene.world.CreateEntity("Transient");
        (void)second;
        scene.dirty = true;
        Require(manager.ReloadCurrentScene(), "Reload of committed scene failed.");
        Require(manager.GetLifecycleState() == SceneLifecycleState::Active,
            "Reload did not return to Active.");
        Require(manager.GetCurrentScene()->world.FindEntity(first) != nullptr,
            "Reload lost persisted entity identity.");
        Require(manager.GetCurrentScene()->world.EntityCount() == 1,
            "Reload retained unsaved transient entities.");
        Require(!manager.HasUnsavedChanges(), "Reloaded scene should be clean.");

        const auto generationBeforeFailure = manager.GetGeneration();
        Require(!manager.OpenScene(path.string() + ".missing"),
            "Opening a missing scene unexpectedly succeeded.");
        Require(manager.GetLifecycleState() == SceneLifecycleState::Active,
            "Failed load did not restore the previous Active state.");
        Require(manager.GetGeneration() == generationBeforeFailure,
            "Failed load changed the active scene generation.");
        Require(manager.GetCurrentScene()->world.FindEntity(first) != nullptr,
            "Failed load damaged the previously active scene.");
        Require(!manager.LastError().empty(), "Failed load did not expose a diagnostic.");

        manager.Close();
        Require(manager.GetLifecycleState() == SceneLifecycleState::Empty &&
            manager.GetCurrentScene() == nullptr,
            "Close did not release the active scene.");
        Require(closed == 1 && activated == 2,
            "Scene activation/close events were not delivered.");
        Require(!transitions.empty(), "Lifecycle transition events were not emitted.");
        std::filesystem::remove(path, ignored);
    }

    void TestFailedOpenFromEmpty()
    {
        SceneManager manager;
        const auto missing = std::filesystem::temp_directory_path() / "GPlatform.SceneLifecycle.Missing.gscene";
        Require(!manager.OpenScene(missing), "Missing scene unexpectedly loaded.");
        Require(manager.GetLifecycleState() == SceneLifecycleState::Empty,
            "Failed first load must leave manager Empty.");
        Require(manager.GetCurrentScene() == nullptr,
            "Failed first load must not publish a partial scene.");
        Require(!manager.LastError().empty(), "Failed first load must expose its error.");
    }
}

int main()
{
    try
    {
        TestCreateSaveReloadAndClose();
        std::cout << "PASS scene create/save/reload/failure recovery/close lifecycle\n";
        TestFailedOpenFromEmpty();
        std::cout << "PASS failed scene load preserves Empty state\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL scene lifecycle: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
