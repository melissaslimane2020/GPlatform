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
        TestAsynchronousSceneLoadKeepsLiveSceneUntilOwnerThreadCommit();
        std::cout << "PASS asynchronous scene loading, owner-thread commit, failure and cancellation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Async scene loading test failure: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}