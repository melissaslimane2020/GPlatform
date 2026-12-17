#pragma once

#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Runtime/FrameExecutionPipeline.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"
#include "GPlatform/Runtime/RuntimePluginManager.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/SceneRuntimeSynchronization.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace GPlatform::Runtime
{
    // Emitted after the runtime scheduler has completed the frame's ECS systems
    // and the scene change journal has been delivered to synchronization consumers.
    struct RuntimeSceneSynchronizedEvent
    {
        Scene::SceneRuntimeSyncContext context;
    };

    // Owns a disposable runtime copy. The editor-authored Scene remains untouched
    // while Play is active and is never used as the simulation World.
    class GameSessionController final
    {
    public:
        explicit GameSessionController(FixedTimestepConfig config = {})
            : m_pipeline(config), m_plugins(m_scheduler, nullptr,
                RuntimePluginCapability::RuntimeSystems | RuntimePluginCapability::Events |
                RuntimePluginCapability::SceneRead | RuntimePluginCapability::SceneWrite,
                [this] { return !m_pipeline.IsExecuting(); })
        {
            RegisterCoreGameplaySystems(m_scheduler);
            (void)m_sceneSynchronization.RegisterConsumer("runtime-event-bridge",
                [this](const Scene::World&, const Scene::SceneRuntimeSyncContext& context)
                {
                    if (m_events)
                        m_events->Publish(RuntimeSceneSynchronizedEvent{context});
                });
            m_scheduler.SetExecutionObserver([this](const std::string& name, double milliseconds,
                bool healthy, const std::string& error)
            {
                m_pipeline.Diagnostics().RecordPhase((std::string("System:") + name).c_str(), milliseconds);
                const auto frame = m_pipeline.GetFrameCount();
                m_pipeline.Diagnostics().RecordSystemHealth(name, healthy, error, frame);
            });
        }

        ~GameSessionController()
        {
            std::string ignored;
            (void)m_plugins.UnloadAll(&ignored);
        }

        [[nodiscard]] bool Start(const Scene::Scene* editorScene, Input::InputSystem& input, Core::EventBus* events = nullptr)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_pipeline.TraceRecorder(), "Runtime.Session.Start");
            if (IsPlaying() || !editorScene) return false;

            const auto snapshotPath = MakeSnapshotPath();
            if (!Scene::SceneSerializer::Save(*editorScene, snapshotPath)) return false;

            auto candidate = std::make_unique<Scene::Scene>();
            const bool loaded = Scene::SceneSerializer::Load(*candidate, snapshotPath);
            std::error_code ignored;
            std::filesystem::remove(snapshotPath, ignored);
            if (!loaded) return false;

            if (!m_plugins.SetEventBus(events)) return false;
            candidate->dirty = false;
            candidate->world.SetEventBus(events);
            m_runtimeScene = std::move(candidate);
            m_events = events;
            ++m_sceneGeneration;
            try
            {
                (void)m_sceneSynchronization.RegisterWith(m_scheduler, *m_runtimeScene, m_sceneGeneration);
            }
            catch (...)
            {
                m_runtimeScene.reset();
                m_events = nullptr;
                (void)m_plugins.SetEventBus(nullptr);
                return false;
            }
            m_pipeline.Reset();
            m_lastInterpolationAlpha = 0.0;
            input.SetActiveContext(Input::InputContext::Game);
            return true;
        }

        void Stop(Input::InputSystem& input) noexcept
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_pipeline.TraceRecorder(), "Runtime.Session.Stop");
            if (m_pipeline.IsExecuting()) return;
            std::string ignored;
            (void)m_plugins.UnloadAll(&ignored);
            (void)m_plugins.SetEventBus(nullptr);
            (void)m_sceneSynchronization.UnregisterFrom(m_scheduler);
            m_runtimeScene.reset();
            m_events = nullptr;
            m_pipeline.Reset();
            m_lastInterpolationAlpha = 0.0;
            input.SetActiveContext(Input::InputContext::Editor);
        }

        template<class ProcessInput, class Update, class Render>
        [[nodiscard]] FrameExecutionResult AdvanceFrame(double frameDeltaSeconds,
            Input::InputSystem& input, ProcessInput&& processInput,
            Update&& update, Render&& render,
            Core::RuntimeTaskCoordinator* taskCoordinator = nullptr,
            Core::JobSystem* jobSystem = nullptr)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_pipeline.TraceRecorder(), "Runtime.Session.AdvanceFrame");
            (void)m_plugins.ProcessPendingFaults(m_pipeline.Diagnostics(), m_pipeline.GetFrameCount());
            if (!m_runtimeScene)
            {
                FrameExecutionResult result{};
                result.error = "No runtime scene is active.";
                return result;
            }
            auto result = m_pipeline.Execute(frameDeltaSeconds, m_runtimeScene->world,
                m_scheduler, input, std::forward<ProcessInput>(processInput),
                std::forward<Update>(update), std::forward<Render>(render),
                taskCoordinator, jobSystem);
            if (result.completed) m_lastInterpolationAlpha = result.timing.interpolationAlpha;
            return result;
        }

        template<class Render>
        [[nodiscard]] FixedTimestepResult Advance(double frameDeltaSeconds,
            Input::InputSystem& input, Render&& render)
        {
            const auto result = AdvanceFrame(frameDeltaSeconds, input,
                [](Input::InputSystem&) { return true; },
                [](double) {},
                std::forward<Render>(render));
            return result.timing;
        }

        [[nodiscard]] bool IsPlaying() const noexcept { return static_cast<bool>(m_runtimeScene); }
        [[nodiscard]] Scene::Scene* GetRuntimeScene() noexcept { return m_runtimeScene.get(); }
        [[nodiscard]] const Scene::Scene* GetRuntimeScene() const noexcept { return m_runtimeScene.get(); }
        [[nodiscard]] Scene::SystemScheduler& Systems() noexcept { return m_scheduler; }
        [[nodiscard]] const Scene::SystemScheduler& Systems() const noexcept { return m_scheduler; }
        [[nodiscard]] RuntimePluginManager& Plugins() noexcept { return m_plugins; }
        [[nodiscard]] const RuntimePluginManager& Plugins() const noexcept { return m_plugins; }
        [[nodiscard]] double GetInterpolationAlpha() const noexcept { return m_lastInterpolationAlpha; }
        [[nodiscard]] RuntimeDiagnostics& Diagnostics() noexcept { return m_pipeline.Diagnostics(); }
        [[nodiscard]] const RuntimeDiagnostics& Diagnostics() const noexcept { return m_pipeline.Diagnostics(); }
        [[nodiscard]] ::GPlatform::Diagnostics::Tracer& TraceRecorder() noexcept { return m_pipeline.TraceRecorder(); }
        [[nodiscard]] const ::GPlatform::Diagnostics::Tracer& TraceRecorder() const noexcept { return m_pipeline.TraceRecorder(); }

    private:
        static std::filesystem::path MakeSnapshotPath()
        {
            static std::atomic<std::uint64_t> sequence{0};
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            return std::filesystem::temp_directory_path() /
                (std::string("gplatform-play-") + std::to_string(stamp) + "-" +
                 std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)) + ".gscene");
        }

        FrameExecutionPipeline m_pipeline;
        Scene::SystemScheduler m_scheduler;
        RuntimePluginManager m_plugins;
        Scene::SceneRuntimeSynchronization m_sceneSynchronization;
        Core::EventBus* m_events = nullptr;
        std::uint64_t m_sceneGeneration = 0;
        std::unique_ptr<Scene::Scene> m_runtimeScene;
        double m_lastInterpolationAlpha = 0.0;
    };
}
