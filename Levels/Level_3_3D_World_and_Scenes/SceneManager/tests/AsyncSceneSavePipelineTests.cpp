#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Scene/AsyncSceneSaver.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace GPlatform::Core;
    using namespace GPlatform::Scene;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void WaitForTerminal(AsyncSceneSaver& saver, std::uint64_t requestId,
        AsyncSceneSaveStatus& status)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline)
        {
            Require(saver.GetStatus(requestId, status), "Save request disappeared.");
            if (status.state == AsyncSceneSaveState::Completed ||
                status.state == AsyncSceneSaveState::Failed ||
                status.state == AsyncSceneSaveState::Cancelled)
                return;
            std::this_thread::yield();
        }
        throw std::runtime_error("Timed out waiting for asynchronous scene save.");
    }

    void TestSnapshotIsIsolatedAndSavedOnWorker()
    {
        Scene source;
        source.id = "async-save-snapshot";
        source.name = L"Async Save Snapshot";
        const EntityId original = source.world.CreateEntity("Snapshot Entity");

        std::string error;
        auto snapshot = AsyncSceneSaver::CreateSnapshot(source, &error);
        Require(snapshot != nullptr, error.c_str());
        Require(snapshot->id == source.id && snapshot->world.FindEntity(original),
            "Snapshot did not preserve scene identity and entity data.");

        source.world.CreateEntity("Mutation After Snapshot");

        const auto path = std::filesystem::temp_directory_path() / "gplatform_async_save_snapshot.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        JobSystem jobs;
        Require(jobs.Start(2), "Could not start asynchronous save worker pool.");
        {
            AsyncSceneSaver saver(jobs);
            const auto requestId = saver.Request(std::move(snapshot), path);
            AsyncSceneSaveStatus status;
            WaitForTerminal(saver, requestId, status);
            Require(status.state == AsyncSceneSaveState::Completed && status.progress == 1.0f,
                status.error.empty() ? "Asynchronous save did not complete." : status.error.c_str());
            Require(std::filesystem::exists(path), "Asynchronous save did not create the scene file.");

            Scene restored;
            Require(SceneSerializer::Load(restored, path), "Saved scene could not be loaded.");
            Require(restored.id == "async-save-snapshot", "Saved snapshot identity changed.");
            Require(restored.world.EntityCount() == 1,
                "Save observed live-scene mutations made after snapshot creation.");
            Require(restored.world.FindEntity(original), "Saved snapshot lost its original entity.");
            Require(saver.Forget(requestId), "Completed save request could not be released.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }

    void TestQueuedSaveCanBeCancelled()
    {
        JobSystem jobs;
        Require(jobs.Start(1), "Could not start cancellation test worker pool.");

        std::promise<void> releaseWorker;
        auto releaseSignal = releaseWorker.get_future().share();
        auto blocker = jobs.Submit(JobPriority::Critical, [releaseSignal] { releaseSignal.wait(); });

        Scene source;
        source.id = "async-save-cancel";
        source.world.CreateEntity("Cancelled Entity");
        std::string error;
        auto snapshot = AsyncSceneSaver::CreateSnapshot(source, &error);
        Require(snapshot != nullptr, error.c_str());

        const auto path = std::filesystem::temp_directory_path() / "gplatform_async_save_cancelled.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        {
            AsyncSceneSaver saver(jobs);
            const auto requestId = saver.Request(std::move(snapshot), path);
            Require(saver.Cancel(requestId), "Queued save request rejected cancellation.");
            releaseWorker.set_value();
            blocker.get();

            AsyncSceneSaveStatus status;
            WaitForTerminal(saver, requestId, status);
            Require(status.state == AsyncSceneSaveState::Cancelled,
                "Cancelled save did not reach the cancelled state.");
            Require(!std::filesystem::exists(path), "Cancelled save unexpectedly wrote a file.");
            Require(saver.Forget(requestId), "Cancelled save request could not be released.");
        }
        (void)jobs.Shutdown();
        std::filesystem::remove(path, ignored);
    }
}

int main()
{
    try
    {
        TestSnapshotIsIsolatedAndSavedOnWorker();
        TestQueuedSaveCanBeCancelled();
        std::cout << "All asynchronous scene save tests passed.\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Asynchronous scene save test failure: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
