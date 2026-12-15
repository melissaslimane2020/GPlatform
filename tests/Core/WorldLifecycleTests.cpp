#include "GPlatform/Scene/WorldLifecycleManager.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/AsyncSceneLoader.hpp"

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

    void TestAsynchronousSceneLoadKeepsLiveSceneUntilOwnerThreadCommit()
    {
        using namespace GPlatform::Core;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.AsyncSceneLoader.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        SceneManager source;
        auto& sourceScene = source.NewScene(L"Async Source");
        const auto sourceId = sourceScene.id;
        const auto sourceEntity = sourceScene.world.CreateEntity("Loaded asynchronously");
        Require(source.SaveCurrentSceneAs(path), "Could not create async loader fixture.");

        JobSystem jobs;
        Require(jobs.Start(2), "Could not start worker pool for async scene loading.");
        {
            AsyncSceneLoader loader(jobs);
            SceneManager destination;
            auto& oldScene = destination.NewScene(L"Keep Running");
            const auto oldId = oldScene.id;

            const auto requestId = loader.Request(path);
            AsyncSceneLoadStatus status;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (std::chrono::steady_clock::now() < deadline)
            {
                Require(loader.GetStatus(requestId, status), "Async request status disappeared.");
                if (status.state == AsyncSceneLoadState::ReadyToCommit ||
                    status.state == AsyncSceneLoadState::Failed)
                    break;
                std::this_thread::yield();
            }

            Require(status.state == AsyncSceneLoadState::ReadyToCommit,
                "Worker did not parse and validate the scene asynchronously.");
            Require(destination.GetCurrentScene() && destination.GetCurrentScene()->id == oldId,
                "Worker modified the live scene before owner-thread commit.");
            Require(destination.GetLifecycleState() == SceneLifecycleState::Active,
                "Existing scene stopped being active while its replacement loaded.");

            std::size_t committed = 0;
            const auto commitDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (committed == 0 && std::chrono::steady_clock::now() < commitDeadline)
            {
                committed += loader.Pump(destination);
                if (committed == 0) std::this_thread::yield();
            }
            Require(committed == 1, "Owner-thread pump did not commit the ready scene.");
            Require(destination.GetCurrentScene() &&
                destination.GetCurrentScene()->id == sourceId,
                "Async commit activated the wrong scene.");
            Require(destination.GetCurrentScene()->world.FindEntity(sourceEntity) != nullptr,
                "Async commit lost loaded entity data.");
            Require(destination.GetCurrentPath() == path &&
                !destination.HasUnsavedChanges(),
                "Async activation did not commit path and clean state.");
            Require(loader.GetStatus(requestId, status) &&
                status.state == AsyncSceneLoadState::Active && status.progress == 1.0f,
                "Async request did not reach the completed state.");
            Require(loader.PendingCount() == 0, "Completed async request remains pending.");
            Require(loader.Forget(requestId), "Completed async request could not be released.");

            SceneManager initiallyEmpty;
            const auto initialRequest = loader.Request(path);
            const auto initialDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            std::size_t initialCommit = 0;
            while (initialCommit == 0 && std::chrono::steady_clock::now() < initialDeadline)
            {
                initialCommit += loader.Pump(initiallyEmpty);
                std::this_thread::yield();
            }
            Require(initialCommit == 1 && initiallyEmpty.GetCurrentScene() &&
                initiallyEmpty.GetCurrentScene()->id == sourceId &&
                initiallyEmpty.GetLifecycleState() == SceneLifecycleState::Active,
                "Async loading could not activate a scene in an initially empty manager.");
            Require(loader.Forget(initialRequest), "Initial async request could not be released.");

            const auto missingRequest = loader.Request(path.string() + ".missing");
            const auto failureDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (std::chrono::steady_clock::now() < failureDeadline)
            {
                (void)loader.Pump(destination);
                Require(loader.GetStatus(missingRequest, status), "Failed request status disappeared.");
                if (status.state == AsyncSceneLoadState::Failed) break;
                std::this_thread::yield();
            }
            Require(status.state == AsyncSceneLoadState::Failed && !status.error.empty(),
                "Missing scene did not produce a visible asynchronous failure.");
            Require(destination.GetCurrentScene() &&
                destination.GetCurrentScene()->id == sourceId,
                "Failed asynchronous load damaged the active scene.");
            Require(loader.Forget(missingRequest), "Failed async request could not be released.");

            const auto cancelledRequest = loader.Request(path);
            Require(loader.Cancel(cancelledRequest), "Active async request could not be cancelled.");
            Require(loader.GetStatus(cancelledRequest, status) &&
                status.state == AsyncSceneLoadState::Cancelled,
                "Cancellation state was not observable.");
            (void)loader.Pump(destination);
            Require(destination.GetCurrentScene()->id == sourceId,
                "Cancelled asynchronous load replaced the active scene.");
            Require(loader.Forget(cancelledRequest), "Cancelled async request could not be released.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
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
        TestAsynchronousSceneLoadKeepsLiveSceneUntilOwnerThreadCommit();
        std::cout << "PASS asynchronous scene loading, owner-thread commit, failure and cancellation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world/scene lifecycle: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
