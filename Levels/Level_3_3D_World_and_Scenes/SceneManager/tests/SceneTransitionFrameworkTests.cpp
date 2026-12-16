#include "GPlatform/Scene/SceneTransitionFramework.hpp"
#include "GPlatform/Core/Guid.hpp"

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
            for (int i = 0; i < 500; ++i)
            {
                (void)transitions.Tick(0.01f);
                const auto phase = transitions.GetSnapshot().phase;
                if (phase == SceneTransitionPhase::Failed) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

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
    void TestSuccessfulSceneActivation()
    {
        Core::JobSystem jobs;
        Require(jobs.Start(2), "worker pool did not start");
        {
            SceneManager scenes;
            (void)scenes.NewScene(L"Before");
            const auto targetPath = std::filesystem::temp_directory_path() /
                "GPlatform.SceneTransition.target.gscene";
            Scene target;
            target.id = Core::NewGuid();
            target.name = L"Target";
            Require(SceneSerializer::Save(target, targetPath), "target scene fixture could not be saved");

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
