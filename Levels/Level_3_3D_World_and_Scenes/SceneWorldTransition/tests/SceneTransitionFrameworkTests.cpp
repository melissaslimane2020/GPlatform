#include "GPlatform/Scene/SceneTransitionFramework.hpp"
#include "GPlatform/Core/Guid.hpp"

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <chrono>

namespace
{
    using namespace GPlatform;
    using namespace GPlatform::Scene;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    std::filesystem::path MakeTargetScene(const char* filename, const wchar_t* name)
    {
        const auto path = std::filesystem::temp_directory_path() / filename;
        GPlatform::Scene::GPlatform::Scene::Scene target;
        target.id = Core::NewGuid();
        target.name = name;
        Require(SceneSerializer::Save(target, path), "target scene fixture could not be saved");
        return path;
    }

    void PumpUntilTerminal(SceneTransitionFramework& transitions)
    {
        for (int i = 0; i < 500; ++i)
        {
            (void)transitions.Tick(0.01f);
            if (transitions.GetSnapshot().terminal) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        throw std::runtime_error("scene transition did not reach a terminal state");
    }

    void TestFailedLoadPreservesActiveScene()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            auto& original = scenes.NewScene(L"Original");
            const auto originalId = original.id;
            const auto originalGeneration = scenes.GetGeneration();

            SceneTransitionFramework transitions(jobs);
            SceneTransitionOptions options;
            options.fadeOutSeconds = 0.0f;
            options.fadeInSeconds = 0.0f;
            const auto missing = std::filesystem::temp_directory_path() /
                "GPlatform.SceneTransition.missing.gscene";
            std::error_code ignored;
            std::filesystem::remove(missing, ignored);

            Require(transitions.Begin(scenes, missing, options), "transition request was rejected");
            PumpUntilTerminal(transitions);

            const auto& result = transitions.GetSnapshot();
            Require(result.phase == SceneTransitionPhase::Failed, "invalid scene did not fail");
            Require(result.terminal && result.overlayAlpha == 0.0f,
                "failed transition did not finish by restoring visibility");
            Require(scenes.GetCurrentScene() && scenes.GetCurrentScene()->id == originalId,
                "failed transition replaced the active scene");
            Require(scenes.GetGeneration() == originalGeneration,
                "failed transition changed scene generation");
        }
        (void)jobs.Shutdown();
    }

    void TestCompetingBeginDoesNotCorruptActiveTransition()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            (void)scenes.NewScene(L"Original");
            const auto target = MakeTargetScene("GPlatform.SceneTransition.concurrent.gscene", L"ConcurrentTarget");
            SceneTransitionFramework transitions(jobs);
            SceneTransitionOptions options;
            options.fadeOutSeconds = 0.25f;
            options.fadeInSeconds = 0.0f;
            Require(transitions.Begin(scenes, target, options), "first transition was rejected");
            const auto before = transitions.GetSnapshot();

            std::atomic<bool> competingAccepted{true};
            std::thread competitor([&]
            {
                competingAccepted.store(transitions.Begin(scenes, target, options), std::memory_order_release);
            });
            competitor.join();

            const auto& after = transitions.GetSnapshot();
            Require(!competingAccepted.load(std::memory_order_acquire),
                "a competing non-owner thread was allowed to begin a transition");
            Require(after.requestId == before.requestId && after.phase == before.phase &&
                after.targetPath == before.targetPath && after.error == before.error &&
                after.overlayAlpha == before.overlayAlpha && !after.terminal,
                "rejected concurrent request modified the active transition snapshot");

            (void)transitions.Cancel();
            PumpUntilTerminal(transitions);
            std::error_code ignored;
            std::filesystem::remove(target, ignored);
        }
        (void)jobs.Shutdown();
    }

    void TestCancellationPreventsActivationAndAllowsRecovery()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            auto& original = scenes.NewScene(L"Original");
            const auto originalId = original.id;
            const auto originalGeneration = scenes.GetGeneration();
            const auto target = MakeTargetScene("GPlatform.SceneTransition.cancel.gscene", L"CancelledTarget");
            SceneTransitionFramework transitions(jobs);
            SceneTransitionOptions options;
            options.fadeOutSeconds = 0.0f;
            options.fadeInSeconds = 0.0f;

            Require(transitions.Begin(scenes, target, options), "cancellable transition was rejected");
            Require(transitions.Cancel(), "cancellation before commit was not accepted");
            PumpUntilTerminal(transitions);
            Require(transitions.GetSnapshot().phase == SceneTransitionPhase::Cancelled,
                "cancelled request did not reach Cancelled");
            Require(transitions.GetSnapshot().overlayAlpha == 0.0f,
                "cancelled transition did not restore visibility");
            Require(scenes.GetCurrentScene() && scenes.GetCurrentScene()->id == originalId &&
                scenes.GetGeneration() == originalGeneration,
                "cancelled request activated or partially replaced the active scene");

            // A terminal cancelled request must not poison the coordinator.
            Require(transitions.Begin(scenes, target, options),
                "a new transition could not start after cancellation");
            PumpUntilTerminal(transitions);
            Require(transitions.GetSnapshot().phase == SceneTransitionPhase::Completed,
                "coordinator did not recover after a cancelled request");
            std::error_code ignored;
            std::filesystem::remove(target, ignored);
        }
        (void)jobs.Shutdown();
    }

    void TestFailureRecoveryAllowsSubsequentTransition()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            (void)scenes.NewScene(L"Original");
            const auto missing = std::filesystem::temp_directory_path() /
                "GPlatform.SceneTransition.recovery-missing.gscene";
            std::error_code ignored;
            std::filesystem::remove(missing, ignored);
            const auto target = MakeTargetScene("GPlatform.SceneTransition.recovery.gscene", L"RecoveryTarget");
            SceneTransitionFramework transitions(jobs);
            SceneTransitionOptions options;
            options.fadeOutSeconds = 0.0f;
            options.fadeInSeconds = 0.0f;

            Require(transitions.Begin(scenes, missing, options), "failing transition was rejected");
            PumpUntilTerminal(transitions);
            Require(transitions.GetSnapshot().phase == SceneTransitionPhase::Failed,
                "missing target did not produce a failed transition");

            Require(transitions.Begin(scenes, target, options),
                "failed transition left the coordinator unable to accept a valid request");
            PumpUntilTerminal(transitions);
            Require(transitions.GetSnapshot().phase == SceneTransitionPhase::Completed,
                "valid transition did not recover after an earlier load failure");
            std::error_code ignoredRemove;
            std::filesystem::remove(target, ignoredRemove);
        }
        (void)jobs.Shutdown();
    }

    void TestSuccessfulSceneActivation()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            (void)scenes.NewScene(L"Before");
            const auto targetPath = MakeTargetScene("GPlatform.SceneTransition.target.gscene", L"Target");
            Scene target;
            Require(SceneSerializer::Load(target, targetPath), "target scene fixture could not be reloaded");

            SceneTransitionFramework transitions(jobs);
            SceneTransitionOptions options;
            options.fadeOutSeconds = 0.0f;
            options.fadeInSeconds = 0.0f;
            Require(transitions.Begin(scenes, targetPath, options), "valid transition was rejected");

            bool activated = false;
            for (int i = 0; i < 500; ++i)
            {
                activated = transitions.Tick(0.01f) || activated;
                if (transitions.GetSnapshot().terminal) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

            Require(activated, "ready target scene was not activated");
            Require(scenes.GetCurrentScene() && scenes.GetCurrentScene()->id == target.id,
                "SceneManager did not switch to the target scene");
            Require(transitions.GetSnapshot().phase == SceneTransitionPhase::Completed,
                "successful transition did not reach Completed");
            std::error_code ignored;
            std::filesystem::remove(targetPath, ignored);
        }
        (void)jobs.Shutdown();
    }
}

int main()
{
    try
    {
        TestFailedLoadPreservesActiveScene();
        std::cout << "PASS failed-load rollback and fade restoration\n";
        TestCompetingBeginDoesNotCorruptActiveTransition();
        std::cout << "PASS concurrent Begin rejection preserves active request\n";
        TestCancellationPreventsActivationAndAllowsRecovery();
        std::cout << "PASS cancellation before commit and subsequent recovery\n";
        TestFailureRecoveryAllowsSubsequentTransition();
        std::cout << "PASS failed-load recovery and subsequent transition\n";
        TestSuccessfulSceneActivation();
        std::cout << "PASS successful asynchronous scene activation\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL scene transition framework: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
