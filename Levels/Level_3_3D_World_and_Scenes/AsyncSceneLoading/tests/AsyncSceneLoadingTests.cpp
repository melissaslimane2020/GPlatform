#include "GPlatform/Scene/AsyncSceneLoader.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace GPlatform::Scene;
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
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

            bool wrongThreadRejected = false;
            std::thread wrongThread([&]
            {
                try { (void)loader.Pump(destination); }
                catch (const std::logic_error&) { wrongThreadRejected = true; }
            });
            wrongThread.join();
            Require(wrongThreadRejected, "Pump accepted a caller other than the SceneManager owner thread.");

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
            const auto forgetDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            bool forgotten = false;
            while (!forgotten && std::chrono::steady_clock::now() < forgetDeadline)
            {
                forgotten = loader.Forget(cancelledRequest);
                if (!forgotten) std::this_thread::yield();
            }
            Require(forgotten, "Cancelled async request could not be released after its worker completed.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

    void TestShutdownDrainClosesAdmissionAndReleasesCandidates()
    {
        using namespace GPlatform::Core;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.AsyncSceneLoader.Drain.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        SceneManager source;
        (void)source.NewScene(L"Drain Fixture");
        Require(source.SaveCurrentSceneAs(path), "Could not create shutdown-drain fixture.");

        JobSystem jobs;
        Require(jobs.Start(1), "Could not start worker pool for shutdown-drain test.");
        {
            AsyncSceneLoader loader(jobs);
            const auto requestId = loader.Request(path);
            loader.BeginShutdown();

            bool rejected = false;
            try { (void)loader.Request(path); }
            catch (const std::logic_error&) { rejected = true; }
            Require(rejected, "Loader accepted a request after shutdown admission closed.");
            Require(loader.WaitForDrain(std::chrono::seconds(5)),
                "Loader did not drain its worker before the deadline.");
            Require(loader.IsDrained(), "Loader reports outstanding work after a successful drain.");

            AsyncSceneLoadStatus status;
            Require(loader.GetStatus(requestId, status), "Drained request record disappeared.");
            Require(status.state == AsyncSceneLoadState::Cancelled ||
                status.state == AsyncSceneLoadState::Failed,
                "Uncommitted work did not reach a terminal state during shutdown.");
            Require(loader.Forget(requestId),
                "Drained terminal request could not be released.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

    void TestUnsavedSceneReplacementRequiresExplicitAuthorization()
    {
        using namespace GPlatform::Core;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.AsyncSceneLoader.Unsaved.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        SceneManager source;
        auto& sourceScene = source.NewScene(L"Replacement Fixture");
        const auto sourceId = sourceScene.id;
        Require(source.SaveCurrentSceneAs(path), "Could not create replacement-policy fixture.");

        JobSystem jobs;
        Require(jobs.Start(1), "Could not start worker pool for replacement-policy test.");
        {
            AsyncSceneLoader loader(jobs);
            SceneManager destination;
            auto& oldScene = destination.NewScene(L"Unsaved Work");
            const auto oldId = oldScene.id;
            (void)oldScene.world.CreateEntity("Unsaved entity");
            Require(destination.HasUnsavedChanges(), "Fixture scene did not become dirty.");
            const auto oldGeneration = destination.GetGeneration();

            auto waitUntilReady = [&](std::uint64_t requestId)
            {
                AsyncSceneLoadStatus status;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (std::chrono::steady_clock::now() < deadline)
                {
                    Require(loader.GetStatus(requestId, status), "Replacement request status disappeared.");
                    if (status.state == AsyncSceneLoadState::ReadyToCommit ||
                        status.state == AsyncSceneLoadState::Failed)
                        return status.state;
                    std::this_thread::yield();
                }
                throw std::runtime_error("Replacement request did not finish worker preparation.");
            };

            const auto guardedRequest = loader.Request(path);
            Require(waitUntilReady(guardedRequest) == AsyncSceneLoadState::ReadyToCommit,
                "Replacement candidate did not become ready.");
            Require(loader.Pump(destination) == 0,
                "Default replacement policy unexpectedly discarded unsaved work.");
            AsyncSceneLoadStatus status;
            Require(loader.GetStatus(guardedRequest, status) &&
                status.state == AsyncSceneLoadState::Failed && !status.error.empty(),
                "Unsaved-scene rejection did not produce a diagnostic.");
            Require(destination.GetCurrentScene() && destination.GetCurrentScene()->id == oldId &&
                destination.GetGeneration() == oldGeneration,
                "Rejected replacement modified the live scene or generation.");
            Require(loader.Forget(guardedRequest), "Rejected replacement request could not be released.");

            const auto authorizedRequest = loader.Request(path);
            Require(waitUntilReady(authorizedRequest) == AsyncSceneLoadState::ReadyToCommit,
                "Authorized replacement candidate did not become ready.");
            Require(loader.Pump(destination, 1, AsyncSceneReplacementPolicy::AllowDiscard) == 1,
                "Explicit discard authorization did not permit scene activation.");
            Require(destination.GetCurrentScene() &&
                destination.GetCurrentScene()->id == sourceId &&
                !destination.HasUnsavedChanges(),
                "Authorized replacement did not activate the prepared scene cleanly.");
            Require(loader.Forget(authorizedRequest),
                "Successfully activated replacement request could not be released.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

    void TestRepeatedCancellationNeverPublishesCancelledCandidates()
    {
        using namespace GPlatform::Core;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.AsyncSceneLoader.CancelRace.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        SceneManager source;
        (void)source.NewScene(L"Cancellation Race Fixture");
        Require(source.SaveCurrentSceneAs(path), "Could not create cancellation-race fixture.");

        JobSystem jobs;
        Require(jobs.Start(2), "Could not start workers for cancellation-race test.");
        {
            AsyncSceneLoader loader(jobs);
            SceneManager destination;
            auto& original = destination.NewScene(L"Cancellation Must Preserve This");
            const auto originalId = original.id;

            constexpr std::size_t iterations = 48;
            for (std::size_t i = 0; i < iterations; ++i)
            {
                const auto id = loader.Request(path);
                Require(loader.Cancel(id), "Cancellation lost before commit reservation.");
                AsyncSceneLoadStatus status;
                Require(loader.GetStatus(id, status) &&
                    status.state == AsyncSceneLoadState::Cancelled,
                    "Cancellation was not immediately observable.");

                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                bool forgotten = false;
                while (!forgotten && std::chrono::steady_clock::now() < deadline)
                {
                    (void)loader.Pump(destination);
                    forgotten = loader.Forget(id);
                    if (!forgotten) std::this_thread::yield();
                }
                Require(forgotten, "Cancelled worker did not become reclaimable.");
                Require(destination.GetCurrentScene() &&
                    destination.GetCurrentScene()->id == originalId,
                    "A cancelled candidate replaced the active scene.");
            }
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

    void TestConcurrentRequestAdmissionIsLinearizedWithShutdown()
    {
        using namespace GPlatform::Core;
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.AsyncSceneLoader.AdmissionRace.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        SceneManager source;
        (void)source.NewScene(L"Admission Race Fixture");
        Require(source.SaveCurrentSceneAs(path), "Could not create admission-race fixture.");

        JobSystem jobs;
        Require(jobs.Start(2), "Could not start workers for admission-race test.");
        {
            AsyncSceneLoader loader(jobs);
            std::mutex acceptedMutex;
            std::vector<std::uint64_t> accepted;
            std::atomic<std::size_t> rejected{0};
            std::vector<std::thread> producers;
            for (std::size_t worker = 0; worker < 6; ++worker)
            {
                producers.emplace_back([&]
                {
                    for (std::size_t i = 0; i < 24; ++i)
                    {
                        try
                        {
                            const auto id = loader.Request(path);
                            std::scoped_lock lock(acceptedMutex);
                            accepted.push_back(id);
                        }
                        catch (const std::logic_error&)
                        {
                            rejected.fetch_add(1, std::memory_order_relaxed);
                            return;
                        }
                    }
                });
            }

            std::this_thread::yield();
            loader.BeginShutdown();
            for (auto& producer : producers) producer.join();

            Require(rejected.load(std::memory_order_relaxed) > 0,
                "Shutdown race did not reject producers after admission closed.");
            Require(loader.WaitForDrain(std::chrono::seconds(15)),
                "Concurrent requests did not drain before JobSystem shutdown.");
            Require(loader.IsDrained(),
                "Admission race left worker futures outstanding.");

            std::scoped_lock lock(acceptedMutex);
            for (const auto id : accepted)
                Require(loader.Forget(id),
                    "A request accepted before shutdown could not be reclaimed after drain.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

}

int main()
{
    try
    {
        TestAsynchronousSceneLoadKeepsLiveSceneUntilOwnerThreadCommit();
        TestShutdownDrainClosesAdmissionAndReleasesCandidates();
        TestUnsavedSceneReplacementRequiresExplicitAuthorization();
        TestRepeatedCancellationNeverPublishesCancelledCandidates();
        TestConcurrentRequestAdmissionIsLinearizedWithShutdown();
        std::cout << "PASS asynchronous scene loading, owner-thread commit, failure, cancellation races, concurrent shutdown admission, drain and replacement policy\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Async scene loading test failure: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}