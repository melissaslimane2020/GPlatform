#include "GPlatform/Runtime/RuntimePluginManager.hpp"
#include "RuntimePluginTestContract.hpp"

#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }
}

int main(int argc, char** argv)
{
    using namespace GPlatform;

    Require(argc == 2);
    const std::filesystem::path pluginPath = argv[1];
    Require(std::filesystem::is_regular_file(pluginPath));

    Scene::SystemScheduler scheduler;
    Core::EventBus events;
    Scene::World world;

    // A host must reject capabilities it has not granted before executing plugin code.
    {
        Runtime::RuntimePluginManager restricted(scheduler, &events,
            Runtime::RuntimePluginCapability::RuntimeSystems);
        std::string error;
        Require(!restricted.Load(pluginPath, &error));
        Require(!error.empty());
        Require(restricted.LoadedCount() == 0);
    }

    Runtime::RuntimePluginManager manager(scheduler, &events);
    std::string error;
    Require(manager.Load(pluginPath, &error));
    Require(error.empty());
    Require(manager.IsLoaded("test.runtime"));
    Require(manager.LoadedCount() == 1);

    const auto info = manager.LoadedPlugins();
    Require(info.size() == 1);
    Require(info[0].id == "test.runtime");
    Require(info[0].versionMajor == 1 && info[0].versionMinor == 2 && info[0].versionPatch == 0);

    // The DLL contributes a real SystemScheduler callback that mutates the live World.
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == 1);

    // The plugin's typed EventBus subscription is live and receives host events.
    int observed = 0;
    events.Publish(RuntimePluginTestEvent{&observed, 7});
    Require(observed == 7);

    // Unload is rejected while the scheduler is executing, preventing code unload
    // while a scheduler callback can still be on the stack.
    bool unloadRejectedDuringUpdate = false;
    const auto guardToken = scheduler.RegisterSystem("PluginUnloadGuard", 100,
        [&](Scene::World&, float)
        {
            unloadRejectedDuringUpdate = !manager.Unload("test.runtime", &error);
        });
    scheduler.Update(world, 0.0f);
    Require(unloadRejectedDuringUpdate);
    Require(manager.IsLoaded("test.runtime"));
    Require(scheduler.UnregisterSystem(guardToken));

    // Unload removes the registered system and event subscription before FreeLibrary.
    Require(manager.Unload("test.runtime", &error));
    Require(error.empty());
    Require(!manager.IsLoaded("test.runtime"));
    Require(manager.LoadedCount() == 0);

    const auto entityCountAfterUnload = world.EntityCount();
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == entityCountAfterUnload);
    events.Publish(RuntimePluginTestEvent{&observed, 11});
    Require(observed == 7);

    Require(!manager.Unload("test.runtime", &error));
    Require(!error.empty());
    return EXIT_SUCCESS;
}
