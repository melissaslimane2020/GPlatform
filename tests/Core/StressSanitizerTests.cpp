#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/EngineRuntime.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/World.hpp"

#include <Windows.h>
#include <Psapi.h>
#include <TlHelp32.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <latch>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;

    struct Profile
    {
        std::string name = "smoke";
        std::size_t workers = 4;
        std::size_t producers = 4;
        std::size_t jobsPerProducer = 2000;
        std::size_t lifecycleCycles = 12;
        std::size_t eventIterations = 2000;
        std::size_t resourceIterations = 500;
        std::size_t entityCount = 5000;
        std::size_t sceneCycles = 12;
        std::size_t soakSeconds = 5;
    };

    void Require(const bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    Profile ParseProfile(const int argc, char** argv)
    {
        Profile profile;
        for (int i = 1; i < argc; ++i)
        {
            const std::string argument = argv[i];
            if (argument == "--profile" && i + 1 < argc)
            {
                profile.name = argv[++i];
                if (profile.name == "standard")
                    profile = {"standard", 6, 6, 10000, 40, 10000, 2000, 20000, 40, 30};
                else if (profile.name == "heavy")
                    profile = {"heavy", 8, 8, 25000, 100, 25000, 5000, 75000, 100, 120};
                else if (profile.name == "soak")
                    profile = {"soak", 8, 8, 50000, 200, 50000, 10000, 100000, 200, 600};
                else if (profile.name != "smoke")
                    throw std::invalid_argument("Unknown profile. Use smoke, standard, heavy, or soak.");
            }
            else if (argument == "--duration-seconds" && i + 1 < argc)
            {
                const auto value = std::stoul(argv[++i]);
                Require(value > 0 && value <= 86400, "Duration must be between 1 and 86400 seconds.");
                profile.soakSeconds = static_cast<std::size_t>(value);
            }
            else
            {
                throw std::invalid_argument("Usage: GPlatformStressTests [--profile smoke|standard|heavy|soak] [--duration-seconds N]");
            }
        }
        return profile;
    }

    void TestJobSystemLifecycleAndShutdownRace(const Profile& profile)
    {
        using GPlatform::Core::JobSystem;
        for (std::size_t cycle = 0; cycle < profile.lifecycleCycles; ++cycle)
        {
            JobSystem jobs;
            Require(jobs.Start(profile.workers), "JobSystem failed to start.");
            Require(jobs.IsRunning(), "JobSystem did not report running.");
            Require(!jobs.Start(1), "JobSystem accepted a duplicate Start.");

            std::atomic<std::size_t> completed{0};
            std::atomic<std::size_t> accepted{0};
            const std::size_t initial = std::min<std::size_t>(256, profile.jobsPerProducer);
            for (std::size_t i = 0; i < initial; ++i)
            {
                (void)jobs.Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });
                accepted.fetch_add(1, std::memory_order_relaxed);
            }

            std::latch ready(static_cast<std::ptrdiff_t>(profile.producers));
            std::latch release(1);
            std::vector<std::thread> producers;
            producers.reserve(profile.producers);
            for (std::size_t producer = 0; producer < profile.producers; ++producer)
            {
                producers.emplace_back([&, producer]
                {
                    ready.count_down();
                    release.wait();
                    for (std::size_t item = 0; item < profile.jobsPerProducer; ++item)
                    {
                        try
                        {
                            (void)jobs.Submit([&completed]
                            {
                                completed.fetch_add(1, std::memory_order_relaxed);
                            });
                            accepted.fetch_add(1, std::memory_order_relaxed);
                        }
                        catch (const std::logic_error&)
                        {
                            break; // Shutdown closed admission; previously accepted work must still drain.
                        }
                    }
                });
            }

            ready.wait();
            release.count_down();
            jobs.Shutdown();
            for (auto& producer : producers) producer.join();

            Require(!jobs.IsRunning(), "JobSystem remained accepting after Shutdown.");
            Require(jobs.WorkerCount() == 0, "JobSystem retained worker threads after Shutdown.");
            Require(accepted.load() == completed.load(), "Shutdown did not drain every accepted task.");

            bool rejected = false;
            try { (void)jobs.Submit([] {}); }
            catch (const std::logic_error&) { rejected = true; }
            Require(rejected, "JobSystem accepted work after Shutdown.");
            Require(jobs.Start(2), "JobSystem could not restart after Shutdown.");
            (void)jobs.Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); }).get();
            jobs.Shutdown();
        }
    }

    struct StressEvent { std::uint64_t sequence = 0; };

    void TestEngineRuntimeLifecycle(const Profile& profile)
    {
        for (std::size_t cycle = 0; cycle < profile.lifecycleCycles; ++cycle)
        {
            GPlatform::Core::EngineRuntime runtime;
            std::atomic<std::size_t> initialized{0};
            std::atomic<std::size_t> shutdown{0};
            runtime.Events().Subscribe<GPlatform::Core::EngineInitializedEvent>(
                [&initialized](const auto&) { initialized.fetch_add(1, std::memory_order_relaxed); });
            runtime.Events().Subscribe<GPlatform::Core::EngineShutdownEvent>(
                [&shutdown](const auto&) { shutdown.fetch_add(1, std::memory_order_relaxed); });

            Require(runtime.Initialize({}, profile.workers), "EngineRuntime failed to initialize.");
            Require(runtime.IsInitialized(), "EngineRuntime state did not become initialized.");
            std::atomic<std::size_t> completed{0};
            for (std::size_t task = 0; task < 128; ++task)
                (void)runtime.Jobs().Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });
            runtime.Shutdown();
            Require(!runtime.IsInitialized(), "EngineRuntime remained initialized after shutdown.");
            Require(!runtime.Jobs().IsRunning(), "EngineRuntime left its JobSystem running after shutdown.");
            Require(initialized.load() == 1 && shutdown.load() == 1,
                    "EngineRuntime lifecycle events were not delivered exactly once.");
            Require(completed.load() == 128, "EngineRuntime shutdown did not drain accepted jobs.");
            runtime.Shutdown(); // Idempotent shutdown must be safe.
        }
    }

    void TestConcurrentEventDispatch(const Profile& profile)
    {
        GPlatform::Core::EventBus events;
        std::atomic<std::uint64_t> callbacks{0};
        std::atomic<std::uint64_t> publications{0};
        const auto persistent = events.Subscribe<StressEvent>(
            [&callbacks](const StressEvent&) { callbacks.fetch_add(1, std::memory_order_relaxed); });

        constexpr std::size_t publisherCount = 4;
        std::atomic<std::size_t> churnFailures{0};
        std::latch ready(static_cast<std::ptrdiff_t>(publisherCount + 1));
        std::latch release(1);
        std::vector<std::thread> publishers;
        for (std::size_t publisher = 0; publisher < publisherCount; ++publisher)
        {
            publishers.emplace_back([&, publisher]
            {
                ready.count_down();
                release.wait();
                for (std::size_t i = 0; i < profile.eventIterations; ++i)
                {
                    events.Publish(StressEvent{static_cast<std::uint64_t>(publisher * profile.eventIterations + i)});
                    publications.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        std::thread subscriptionChurn([&]
        {
            ready.count_down();
            release.wait();
            for (std::size_t i = 0; i < profile.eventIterations; ++i)
            {
                const auto token = events.Subscribe<StressEvent>(
                    [&callbacks](const StressEvent&) { callbacks.fetch_add(1, std::memory_order_relaxed); });
                if (!events.Unsubscribe<StressEvent>(token)) churnFailures.fetch_add(1, std::memory_order_relaxed);
            }
        });

        ready.wait();
        release.count_down();
        for (auto& publisher : publishers) publisher.join();
        subscriptionChurn.join();
        Require(churnFailures.load() == 0, "Concurrent event unsubscription failed.");
        Require(publications.load() == publisherCount * profile.eventIterations,
                "Event publishers lost iterations.");
        Require(callbacks.load() >= publications.load(), "Persistent event subscriber missed publications.");
        Require(events.Unsubscribe<StressEvent>(persistent), "Persistent event subscription could not be removed.");
        events.Clear();
    }

    struct StressResource { std::vector<std::uint32_t> payload; };

    void TestConcurrentResourceCache(const Profile& profile)
    {
        GPlatform::Core::EventBus events;
        std::atomic<std::size_t> loadedEvents{0};
        events.Subscribe<GPlatform::Core::ResourceLoadedEvent>(
            [&loadedEvents](const auto&) { loadedEvents.fetch_add(1, std::memory_order_relaxed); });
        GPlatform::Core::ResourceManager resources(&events);
        std::atomic<std::size_t> loaderCalls{0};
        std::mutex resultsMutex;
        std::vector<std::shared_ptr<StressResource>> results;
        std::atomic<std::size_t> invalidLoads{0};
        constexpr std::size_t threadCount = 8;
        std::latch ready(static_cast<std::ptrdiff_t>(threadCount));
        std::latch release(1);
        std::vector<std::thread> workers;
        for (std::size_t worker = 0; worker < threadCount; ++worker)
        {
            workers.emplace_back([&]
            {
                ready.count_down();
                release.wait();
                for (std::size_t i = 0; i < profile.resourceIterations; ++i)
                {
                    auto resource = resources.Load<StressResource>("stress/shared.resource",
                        [&loaderCalls](const std::filesystem::path&)
                        {
                            loaderCalls.fetch_add(1, std::memory_order_relaxed);
                            auto value = std::make_shared<StressResource>();
                            value->payload.resize(256, 0xC0FFEEu);
                            return value;
                        });
                    if (!resource || resource->payload.size() != 256)
                        invalidLoads.fetch_add(1, std::memory_order_relaxed);
                    std::scoped_lock lock(resultsMutex);
                    results.push_back(std::move(resource));
                }
            });
        }
        ready.wait();
        release.count_down();
        for (auto& worker : workers) worker.join();

        Require(invalidLoads.load() == 0, "Concurrent resource load returned an invalid resource.");
        Require(results.size() == threadCount * profile.resourceIterations,
                "Resource cache lost concurrent requests.");
        const auto canonical = results.front();
        for (const auto& result : results)
            Require(result == canonical, "Concurrent cache callers received different cached instances.");
        Require(resources.Count() == 1, "Concurrent cache inserted duplicate entries.");
        Require(loadedEvents.load() == 1, "Resource cache emitted an unexpected load-event count.");
        Require(resources.Unload("stress/shared.resource"), "Resource unload failed.");
        Require(resources.Count() == 0 && !resources.Find<StressResource>("stress/shared.resource"),
                "Unloaded resource remained in the cache.");
        Require(canonical->payload.front() == 0xC0FFEEu,
                "Outstanding shared ownership did not preserve the resource after unload.");

        const auto failed = resources.Load<StressResource>("stress/missing.resource",
            [](const std::filesystem::path&) -> std::shared_ptr<StressResource> { return {}; });
        Require(!failed && resources.Count() == 0, "Failed loader left a cached resource.");
    }

    struct StressComponent { std::uint64_t value = 0; };

    void TestWorldAndAllocatorLifecycle(const Profile& profile)
    {
        GPlatform::Scene::World world;
        world.ReserveEntities(profile.entityCount);
        std::vector<GPlatform::Scene::EntityId> entities;
        entities.reserve(profile.entityCount);
        for (std::size_t i = 0; i < profile.entityCount; ++i)
        {
            const auto entity = world.CreateEntity("Stress entity");
            entities.push_back(entity);
            (void)world.AddComponent<StressComponent>(entity, StressComponent{static_cast<std::uint64_t>(i)});
            Require(world.GetComponent<StressComponent>(entity) != nullptr,
                    "World failed to add a stress component.");
        }
        Require(world.EntityCount() == profile.entityCount, "World entity count mismatch after bulk creation.");

        std::size_t visited = 0;
        world.ForEach<StressComponent>([&](const auto, StressComponent& component)
        {
            Require(component.value < profile.entityCount, "World component payload was corrupted.");
            ++visited;
        });
        Require(visited == profile.entityCount, "World query did not visit every stress entity.");

        for (std::size_t i = 0; i < entities.size(); i += 2)
            Require(world.DestroyEntity(entities[i]), "World failed to destroy a live stress entity.");
        Require(world.EntityCount() == profile.entityCount - (profile.entityCount + 1) / 2,
                "World entity count mismatch after destruction.");
        for (std::size_t i = 0; i < entities.size(); i += 2)
            Require(!world.DestroyEntity(entities[i]), "World accepted a duplicate entity destruction.");

        GPlatform::Core::LinearArena arena(1024 * 1024);
        for (std::size_t i = 0; i < 4096; ++i)
            (void)arena.Allocate(64, alignof(std::max_align_t));
        Require(arena.Used() > 0 && arena.Available() < arena.Capacity(),
                "LinearArena allocation accounting failed.");
        arena.Reset();
        Require(arena.Used() == 0 && arena.Available() == arena.Capacity(),
                "LinearArena reset did not release the frame region.");

        GPlatform::Core::PoolAllocator pool(64, 1024);
        std::vector<void*> blocks;
        blocks.reserve(pool.Capacity());
        for (std::size_t i = 0; i < pool.Capacity(); ++i) blocks.push_back(pool.Allocate());
        Require(pool.InUse() == pool.Capacity(), "PoolAllocator did not account for all blocks.");
        bool exhausted = false;
        try { (void)pool.Allocate(); }
        catch (const std::bad_alloc&) { exhausted = true; }
        Require(exhausted, "PoolAllocator did not report capacity exhaustion.");
        for (void* block : blocks) pool.Deallocate(block);
        Require(pool.InUse() == 0, "PoolAllocator retained blocks after full release.");
    }

    void TestSceneManagerLifecycle(const Profile& profile)
    {
        GPlatform::Core::EventBus events;
        std::atomic<std::size_t> activated{0};
        std::atomic<std::size_t> closed{0};
        events.Subscribe<GPlatform::Scene::SceneActivatedEvent>(
            [&activated](const auto&) { activated.fetch_add(1, std::memory_order_relaxed); });
        events.Subscribe<GPlatform::Scene::SceneClosedEvent>(
            [&closed](const auto&) { closed.fetch_add(1, std::memory_order_relaxed); });

        const auto directory = std::filesystem::temp_directory_path() / "GPlatformStressLifecycle";
        std::filesystem::create_directories(directory);
        GPlatform::Scene::SceneManager scenes;
        scenes.SetEventBus(&events);
        for (std::size_t cycle = 0; cycle < profile.sceneCycles; ++cycle)
        {
            auto& scene = scenes.NewScene(L"Stress lifecycle");
            const auto entity = scene.world.CreateEntity("Lifecycle entity");
            Require(entity != 0, "Scene world failed to create an entity.");
            const auto path = directory / ("scene-" + std::to_string(cycle) + ".gscene");
            Require(scenes.SaveCurrentSceneAs(path), "SceneManager failed to save a stress scene.");
            Require(scenes.OpenScene(path), "SceneManager failed to reopen a saved stress scene.");
            Require(scenes.GetCurrentScene() != nullptr &&
                    scenes.GetCurrentScene()->world.EntityCount() == 1,
                    "SceneManager reopened an unexpected scene state.");
            scenes.Close();
            Require(scenes.GetCurrentScene() == nullptr, "SceneManager retained a scene after Close.");
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        Require(activated.load() == profile.sceneCycles * 2,
                "SceneManager activation event count did not match lifecycle operations.");
        Require(closed.load() == profile.sceneCycles,
                "SceneManager close event count did not match lifecycle operations.");
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    void RunSoak(const Profile& profile)
    {
        const auto deadline = Clock::now() + std::chrono::seconds(static_cast<std::chrono::seconds::rep>(profile.soakSeconds));
        std::uint64_t iterations = 0;
        while (Clock::now() < deadline)
        {
            GPlatform::Core::JobSystem jobs;
            Require(jobs.Start(profile.workers), "Soak JobSystem failed to start.");
            std::atomic<std::uint64_t> completed{0};
            constexpr std::size_t batchSize = 256;
            for (std::size_t i = 0; i < batchSize; ++i)
                (void)jobs.Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });
            jobs.Shutdown();
            Require(completed.load() == batchSize, "Soak batch lost accepted jobs.");
            ++iterations;
        }
        std::cout << "soak_iterations=" << iterations << '\n';
    }

    void PrintProcessMetrics()
    {
        PROCESS_MEMORY_COUNTERS memory{};
        memory.cb = static_cast<DWORD>(sizeof(memory));
        if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
        {
            std::cout << "working_set_bytes=" << memory.WorkingSetSize
                      << " peak_working_set_bytes=" << memory.PeakWorkingSetSize << '\n';
        }

        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot != INVALID_HANDLE_VALUE)
        {
            THREADENTRY32 entry{};
            entry.dwSize = static_cast<DWORD>(sizeof(entry));
            std::size_t processThreads = 0;
            if (Thread32First(snapshot, &entry))
            {
                do
                {
                    if (entry.th32OwnerProcessID == GetCurrentProcessId()) ++processThreads;
                } while (Thread32Next(snapshot, &entry));
            }
            CloseHandle(snapshot);
            std::cout << "process_thread_count=" << processThreads << '\n';
        }
    }
}

int main(int argc, char** argv)
{
    const auto started = Clock::now();
    try
    {
        const auto profile = ParseProfile(argc, argv);
        std::cout << "profile=" << profile.name << '\n';
        TestJobSystemLifecycleAndShutdownRace(profile);
        std::cout << "PASS JobSystem lifecycle, concurrent submit/shutdown, drain and restart\n";
        TestEngineRuntimeLifecycle(profile);
        std::cout << "PASS EngineRuntime initialize/shutdown, event delivery and job draining\n";
        TestConcurrentEventDispatch(profile);
        std::cout << "PASS EventBus concurrent publish and subscription churn\n";
        TestConcurrentResourceCache(profile);
        std::cout << "PASS ResourceManager concurrent cache, unload ownership and loader failure\n";
        TestWorldAndAllocatorLifecycle(profile);
        std::cout << "PASS World ECS lifecycle and allocator exhaustion/release\n";
        TestSceneManagerLifecycle(profile);
        std::cout << "PASS SceneManager repeated save/open/close lifecycle\n";
        if (profile.name == "soak" || profile.soakSeconds > 5)
        {
            RunSoak(profile);
            std::cout << "PASS long-running job-system soak\n";
        }
        PrintProcessMetrics();
        const auto elapsed = std::chrono::duration<double>(Clock::now() - started).count();
        std::cout << "result=PASS duration_seconds=" << elapsed << '\n';
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "result=FAIL error=" << error.what() << '\n';
        return 1;
    }
}
