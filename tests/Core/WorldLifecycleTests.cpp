#include "GPlatform/Scene/WorldLifecycleManager.hpp"
#include "GPlatform/Scene/SceneManager.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace GPlatform::Scene;
    struct Counter { int value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestCompleteLifecycle()
    {
        GPlatform::Core::EventBus events;
        std::vector<WorldLifecycleChangedEvent> transitions;
        events.Subscribe<WorldLifecycleChangedEvent>(
            [&](const auto& event) { transitions.push_back(event); });

        WorldLifecycleManager manager(&events);
        Require(manager.State() == WorldLifecycleState::Empty, "Initial state must be Empty.");
        Require(manager.Create(), "World creation failed.");
        Require(manager.State() == WorldLifecycleState::Created, "Created transition missing.");

        int initialized = 0;
        int cleaned = 0;
        Require(manager.AddInitializer([&](World& world, std::string&)
        {
            ++initialized;
            const auto id = world.CreateEntity("bootstrap");
            world.AddComponent<Counter>(id, Counter{7});
            return true;
        }), "Initializer registration failed.");
        Require(manager.AddCleanup([&](World& world)
        {
            cleaned += static_cast<int>(world.EntityCount());
        }), "Cleanup registration failed.");
        Require(manager.Initialize(), "World initialization failed.");
        Require(manager.State() == WorldLifecycleState::Ready, "Ready transition missing.");

        int ticks = 0;
        const auto token = manager.RegisterSystem("counter", 0,
            [&](World& world, float delta)
            {
                ++ticks;
                world.ForEach<Counter>([delta](EntityId, Counter& value)
                {
                    value.value += static_cast<int>(delta * 10.0f);
                });
            });
        Require(token != 0, "System registration returned an invalid token.");
        Require(manager.Start(), "World start failed.");
        Require(manager.Tick(0.5f), "Running world tick failed.");
        Require(ticks == 1, "Registered ECS system did not execute.");
        Require(manager.GetWorld()->GetComponent<Counter>(1)->value == 12,
            "System update did not mutate live world component.");
        Require(manager.Pause(), "World pause failed.");
        Require(!manager.Tick(0.5f), "Paused world accepted a tick.");
        Require(manager.Resume(), "World resume failed.");
        Require(manager.Tick(0.5f), "Resumed world tick failed.");
        Require(manager.Stop(), "World stop failed.");
        Require(manager.State() == WorldLifecycleState::Stopped, "Stopped transition missing.");
        Require(cleaned == 1, "Cleanup hook did not receive the live world exactly once.");

        const auto oldHandle = manager.GetWorld()->GetHandle(1);
        const auto oldWorldId = manager.GetWorld()->GetWorldId();
        Require(manager.Reset(), "World reset/reinitialization failed.");
        Require(manager.State() == WorldLifecycleState::Ready, "Reset must return an initialized Ready world.");
        Require(manager.Generation() == 2, "Reset did not advance the world generation.");
        Require(manager.GetWorld()->GetWorldId() != oldWorldId, "Reset reused the previous world identity.");
        Require(!manager.GetWorld()->IsAlive(oldHandle), "Old world entity handle remained valid after reset.");
        Require(initialized == 2, "Reset did not rerun initialization hooks.");
        Require(cleaned == 1, "Reset reran cleanup for an already stopped world.");

        Require(manager.Shutdown(), "World shutdown failed.");
        Require(manager.State() == WorldLifecycleState::Disposed, "Disposed transition missing.");
        Require(manager.GetWorld() == nullptr && manager.GetScheduler() == nullptr,
            "Shutdown retained world or scheduler resources.");
        Require(cleaned == 2, "Shutdown did not clean up the reset world's resources.");
        Require(!transitions.empty(), "Lifecycle transitions were not published.");
    }

    void TestInitializationRollbackAndIllegalTransitions()
    {
        WorldLifecycleManager manager;
        Require(!manager.Start(), "Start from Empty must be rejected.");
        Require(manager.Create(), "World creation failed.");
        int cleanupCalls = 0;
        bool failFirstInitialization = true;
        Require(manager.AddCleanup([&](World&) { ++cleanupCalls; }), "Cleanup registration failed.");
        Require(manager.AddInitializer([&](World&, std::string& error)
        {
            if (failFirstInitialization)
            {
                failFirstInitialization = false;
                error = "intentional initialization failure";
                return false;
            }
            return true;
        }), "Initializer registration failed.");
        std::string error;
        Require(!manager.Initialize(&error), "Rejected initialization was accepted.");
        Require(manager.State() == WorldLifecycleState::Failed, "Initialization failure state missing.");
        Require(cleanupCalls == 1, "Initialization rollback did not release acquired resources.");
        Require(!error.empty(), "Initialization failure did not expose a diagnostic.");
        Require(manager.Reset(), "Failed world could not be reinitialized.");
        Require(manager.State() == WorldLifecycleState::Ready, "Retry should finish in Ready state.");
        Require(manager.Shutdown(), "Shutdown after recovery failed.");
        Require(cleanupCalls == 2, "Shutdown did not clean up the recovered world.");
    }

    void TestSceneCreateSaveReloadAndFailureRecovery()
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

        scene.world.CreateEntity("Transient");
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
        Require(closed == 2 && activated == 2,
            "Scene activation/close events were not delivered.");
        Require(!transitions.empty(), "Lifecycle transition events were not emitted.");
        std::filesystem::remove(path, ignored);
    }

    void TestFailedSceneOpenFromEmpty()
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
        TestCompleteLifecycle();
        std::cout << "PASS world create/initialize/run/pause/resume/stop/reset/shutdown\n";
        TestInitializationRollbackAndIllegalTransitions();
        std::cout << "PASS world transition validation and initialization rollback\n";
        TestSceneCreateSaveReloadAndFailureRecovery();
        std::cout << "PASS scene create/save/reload/failure recovery/close lifecycle\n";
        TestFailedSceneOpenFromEmpty();
        std::cout << "PASS failed scene load preserves Empty state\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world/scene lifecycle: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
