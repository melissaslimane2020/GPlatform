#include "GPlatform/Scene/WorldLifecycleManager.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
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
        Require(cleaned == 2, "Shutdown did not release the reset world's resources.");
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
}

int main()
{
    try
    {
        TestCompleteLifecycle();
        std::cout << "PASS world create/initialize/run/pause/resume/stop/reset/shutdown\n";
        TestInitializationRollbackAndIllegalTransitions();
        std::cout << "PASS world transition validation and initialization rollback\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world lifecycle: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
