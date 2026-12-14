#include "GPlatform/Core/EngineRuntime.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition)
        {
            OutputDebugStringA(message);
            OutputDebugStringA("\n");
            std::abort();
        }
    }

    struct IntegrationResource
    {
        explicit IntegrationResource(int value) : value(value) {}
        int value = 0;
    };

    void TestStartupFailureAndRetry(const std::filesystem::path& root)
    {
        // Force a real configuration-profile failure before core subsystems start.
        // The same EngineRuntime instance must be reusable after the failure.
        Require(_putenv_s("GPLATFORM_PROFILE", "GPlatform.Invalid.Integration.Profile") == 0,
            "Could not set the invalid-profile fault injection.");

        GPlatform::Core::EngineRuntime runtime;
        Require(!runtime.Initialize(root / L"failed-startup.cfg", 1),
            "EngineRuntime unexpectedly accepted an invalid startup profile.");
        Require(!runtime.IsInitialized(), "Failed startup left EngineRuntime initialized.");
        Require(runtime.LifecycleState() == GPlatform::Core::RuntimeLifecycleState::Faulted,
            "Failed startup did not publish the Faulted lifecycle state.");
        Require(!runtime.Jobs().IsRunning(), "Failed startup left worker threads running.");

        Require(_putenv_s("GPLATFORM_PROFILE", "") == 0,
            "Could not clear the invalid-profile fault injection.");
        Require(runtime.Initialize(root / L"recovered-startup.cfg", 2),
            "EngineRuntime could not recover by initializing after a startup failure.");
        Require(runtime.IsInitialized() && runtime.Jobs().IsRunning(),
            "Recovered startup did not start the real runtime services.");
        runtime.Shutdown();
        Require(!runtime.IsInitialized() && !runtime.Jobs().IsRunning(),
            "Recovered runtime did not shut down cleanly.");
    }

    void TestCompleteLifecycleAndFaultRecovery(const std::filesystem::path& root)
    {
        using namespace GPlatform::Core;

        EngineRuntime runtime;
        std::vector<RuntimeEventKind> lifecycle;
        const auto eventToken = runtime.RuntimeEvents().Subscribe(
            [&](const RuntimeEvent& event)
            {
                lifecycle.push_back(event.kind);
            });

        std::atomic<std::size_t> initializedEvents{0};
        std::atomic<std::size_t> shutdownEvents{0};
        runtime.Events().Subscribe<EngineInitializedEvent>(
            [&](const auto&) { initializedEvents.fetch_add(1, std::memory_order_relaxed); });
        runtime.Events().Subscribe<EngineShutdownEvent>(
            [&](const auto&) { shutdownEvents.fetch_add(1, std::memory_order_relaxed); });

        const auto configPath = root / L"complete-lifecycle.cfg";
        Require(runtime.Initialize(configPath, 3), "EngineRuntime initialization failed.");
        Require(runtime.LifecycleState() == RuntimeLifecycleState::Running,
            "EngineRuntime did not enter Running.");
        Require(runtime.Resources().IsAcceptingLoads(),
            "ResourceManager did not enter its accepting state.");
        Require(initializedEvents.load(std::memory_order_relaxed) == 1,
            "EngineInitializedEvent was not delivered exactly once.");

        // Exercise the actual runtime worker pool and wait for every accepted job.
        std::atomic<std::size_t> completedJobs{0};
        std::vector<std::future<void>> jobs;
        jobs.reserve(96);
        for (std::size_t i = 0; i < 96; ++i)
        {
            jobs.push_back(runtime.Jobs().Submit(
                [&completedJobs] { completedJobs.fetch_add(1, std::memory_order_relaxed); }));
        }
        for (auto& job : jobs) job.get();
        Require(completedJobs.load(std::memory_order_relaxed) == jobs.size(),
            "The runtime worker pool lost accepted work.");

        // Load, cache, reload and unload a real typed resource through the
        // EngineRuntime-owned ResourceManager.
        std::size_t resourceLoadedEvents = 0;
        std::size_t resourceReloadedEvents = 0;
        std::size_t resourceUnloadedEvents = 0;
        runtime.Events().Subscribe<ResourceLoadedEvent>(
            [&](const auto&) { ++resourceLoadedEvents; });
        runtime.Events().Subscribe<ResourceReloadedEvent>(
            [&](const auto&) { ++resourceReloadedEvents; });
        runtime.Events().Subscribe<ResourceUnloadedEvent>(
            [&](const auto&) { ++resourceUnloadedEvents; });

        const auto resourcePath = root / L"runtime-integration-resource.bin";
        const auto first = runtime.Resources().Load<IntegrationResource>(resourcePath,
            [](const auto&) { return std::make_shared<IntegrationResource>(10); });
        Require(first && first->value == 10, "ResourceManager failed to load the integration resource.");
        Require(runtime.Resources().Find<IntegrationResource>(resourcePath) == first,
            "ResourceManager cache did not return the canonical resource.");
        const auto replacement = runtime.Resources().Reload<IntegrationResource>(resourcePath,
            [](const auto&) { return std::make_shared<IntegrationResource>(20); });
        Require(replacement && replacement->value == 20 && first->value == 10,
            "Resource reload did not replace the cache while preserving existing handles.");
        Require(resourceLoadedEvents == 1 && resourceReloadedEvents == 1,
            "Resource lifecycle notifications were not emitted exactly once.");
        Require(runtime.Resources().Unload(resourcePath),
            "ResourceManager failed to unload the integration resource.");
        Require(!runtime.Resources().Find<IntegrationResource>(resourcePath),
            "Unloaded resource remained discoverable.");
        Require(resourceUnloadedEvents == 1,
            "Resource unload notification was not emitted exactly once.");

        // Exercise dependency-aware recovery against the real frame arena and
        // worker pool registered by EngineRuntime::Initialize.
        Require(runtime.Faults().ReportFault("frame-memory",
            "Injected integration fault", RuntimeFaultSeverity::Serious),
            "RuntimeFaultRecovery rejected the registered frame-memory fault.");
        Require(runtime.Faults().IsFaulted("frame-memory"), "Injected runtime fault was not recorded.");
        Require(runtime.Faults().Recover("frame-memory", 2),
            "RuntimeFaultRecovery failed to restart frame memory and its job-system dependent.");
        Require(!runtime.Faults().IsFaulted("frame-memory") && runtime.Jobs().IsRunning(),
            "Fault recovery did not clear the fault and restore the worker pool.");

        // A job worker cannot join its own pool. Calling Shutdown from that worker
        // must only request teardown; resources and other workers remain alive until
        // the engine-owning thread performs the ordered shutdown.
        auto workerShutdown = runtime.Jobs().Submit([&runtime]
        {
            runtime.Shutdown();
            return runtime.ShutdownRequested();
        });
        Require(workerShutdown.get(),
            "Worker-originated engine shutdown was not recorded as a deferred request.");
        Require(runtime.IsInitialized() && runtime.Jobs().IsRunning() &&
                runtime.Resources().IsAcceptingLoads(),
            "Worker-originated shutdown tore down resources before the pool could be joined.");

        runtime.BeginFrame();
        runtime.Shutdown();
        Require(!runtime.ShutdownRequested(),
            "Completed owner-thread shutdown did not clear the deferred request.");
        Require(!runtime.IsInitialized(), "EngineRuntime remained initialized after shutdown.");
        Require(runtime.LifecycleState() == RuntimeLifecycleState::Stopped,
            "EngineRuntime did not enter Stopped.");
        Require(!runtime.Jobs().IsRunning() && runtime.Jobs().WorkerCount() == 0,
            "EngineRuntime retained worker threads after shutdown.");
        Require(!runtime.Resources().IsAcceptingLoads() && runtime.Resources().Count() == 0,
            "EngineRuntime did not close and clear its resource cache.");
        Require(!runtime.Resources().Load<IntegrationResource>(resourcePath,
            [](const auto&) { return std::make_shared<IntegrationResource>(30); }),
            "ResourceManager accepted a new load after runtime shutdown.");
        Require(initializedEvents.load(std::memory_order_relaxed) == 1 &&
                shutdownEvents.load(std::memory_order_relaxed) == 1,
            "Engine lifecycle events were not delivered exactly once.");
        Require(runtime.RuntimeEvents().PendingCount() == 0,
            "Runtime event orchestrator retained pending lifecycle events.");
        Require(runtime.RuntimeEvents().Unsubscribe(eventToken),
            "Runtime lifecycle observer could not be unsubscribed.");

        const std::vector<RuntimeEventKind> expected{
            RuntimeEventKind::StateChanged,
            RuntimeEventKind::StartupBeginning,
            RuntimeEventKind::StateChanged,
            RuntimeEventKind::EngineStarted,
            RuntimeEventKind::FaultReported,
            RuntimeEventKind::SystemError,
            RuntimeEventKind::StateChanged,
            RuntimeEventKind::ShutdownBeginning,
            RuntimeEventKind::StateChanged,
            RuntimeEventKind::EngineStopped
        };
        Require(lifecycle == expected,
            "Runtime lifecycle/fault event order did not match the complete integration scenario.");

        // Shutdown is idempotent and must not publish duplicate engine events.
        runtime.Shutdown();
        Require(shutdownEvents.load(std::memory_order_relaxed) == 1,
            "Repeated shutdown delivered a duplicate EngineShutdownEvent.");
    }
}

int main()
{
    const auto root = std::filesystem::temp_directory_path() / L"GPlatformRuntimeIntegrationTests";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);
    Require(!error, "Could not create the runtime integration-test directory.");

    try
    {
        TestStartupFailureAndRetry(root);
        TestCompleteLifecycleAndFaultRecovery(root);
        std::filesystem::remove_all(root, error);
        return 0;
    }
    catch (...)
    {
        std::filesystem::remove_all(root, error);
        throw;
    }
}
