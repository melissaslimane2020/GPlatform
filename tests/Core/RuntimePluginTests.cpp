#include "GPlatform/Runtime/RuntimePluginManager.hpp"
#include "RuntimePluginTestContract.hpp"
#include "GPlatform/Runtime/RuntimeDiagnostics.hpp"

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

    // The DLL registers a real scheduler callback that mutates the live World
    // only through the host capability table.
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == 1);
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == 1);

    // Reload replaces the loaded DLL at a safe point and re-registers its callbacks.
    Require(manager.Reload("test.runtime", pluginPath, &error));
    Require(error.empty() && manager.IsLoaded("test.runtime"));
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == 1);

    // A callback failure is contained, reported to diagnostics, and disabled before
    // the next frame rather than escaping into the engine frame loop.
    int observed = 0;
    const RuntimePluginTestEvent event{&observed, 7};
    Require(manager.PublishEvent("test.event", &event, sizeof(event)));
    Require(observed == 7);
    const RuntimePluginTestEvent failNextTick{&observed, 0, true};
    Require(manager.PublishEvent("test.event", &failNextTick, sizeof(failNextTick)));
    scheduler.Update(world, 1.0f / 60.0f);
    Runtime::RuntimeDiagnostics diagnostics;
    Require(manager.ProcessPendingFaults(diagnostics, 3) == 1);
    const auto pluginStatus = manager.LoadedPlugins();
    Require(pluginStatus.size() == 1 && !pluginStatus[0].healthy);
    Require(!pluginStatus[0].lastError.empty());
    const auto diagnosticSnapshot = diagnostics.Snapshot();
    Require(!diagnosticSnapshot.systems.empty());
    Require(diagnosticSnapshot.systems.back().system == "Plugin:test.runtime");
    Require(!diagnosticSnapshot.systems.back().healthy);

    // Unload is rejected while the scheduler is executing.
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

    // Unload unregisters systems and event callbacks before FreeLibrary.
    Require(manager.Unload("test.runtime", &error));
    Require(error.empty());
    Require(!manager.IsLoaded("test.runtime"));
    Require(manager.LoadedCount() == 0);

    const auto entityCountAfterUnload = world.EntityCount();
    scheduler.Update(world, 1.0f / 60.0f);
    Require(world.EntityCount() == entityCountAfterUnload);
    const RuntimePluginTestEvent afterUnload{&observed, 11, false};
    Require(manager.PublishEvent("test.event", &afterUnload, sizeof(afterUnload)));
    Require(observed == 7);

    Require(!manager.Unload("test.runtime", &error));
    Require(!error.empty());
    return EXIT_SUCCESS;
}
