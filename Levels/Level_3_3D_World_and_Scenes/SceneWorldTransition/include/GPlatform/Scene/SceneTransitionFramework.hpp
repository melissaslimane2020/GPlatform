#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Scene/AsyncSceneLoader.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <exception>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace GPlatform::Scene
{
    enum class SceneTransitionPhase : std::uint8_t
    {
        Idle, FadeOut, WaitingForLoad, FadeIn, Completed, Failed, Cancelled
    };

    struct SceneTransitionOptions
    {
        float fadeOutSeconds = 0.25f;
        float fadeInSeconds = 0.25f;
        std::filesystem::path outgoingSnapshot;
    };

    struct SceneTransitionSnapshot
    {
        std::uint64_t requestId = 0;
        SceneTransitionPhase phase = SceneTransitionPhase::Idle;
        float progress = 0.0f;
        float overlayAlpha = 0.0f;
        std::filesystem::path targetPath;
        std::string error;
        bool terminal = true;
    };

    struct SceneTransitionChangedEvent
    {
        SceneTransitionSnapshot snapshot;
    };

    // Owner-thread coordinator. Parsing runs on JobSystem workers; scene
    // activation and transition state changes happen only in Tick().
    // The renderer consumes overlayAlpha to draw the full-screen fade.
    class SceneTransitionFramework final
    {
    public:
        SceneTransitionFramework(Core::JobSystem& jobs, Core::EventBus* events = nullptr)
            : m_loader(jobs), m_events(events) {}

        SceneTransitionFramework(const SceneTransitionFramework&) = delete;
        SceneTransitionFramework& operator=(const SceneTransitionFramework&) = delete;

        [[nodiscard]] bool Begin(SceneManager& scenes,
            const std::filesystem::path& targetPath,
            const SceneTransitionOptions& options = {})
        {
            std::scoped_lock lock(m_stateMutex);
            if (!CheckOwnerThread()) return false;
            // Reject a competing request without changing the active request or its fade.
            if (!IsTerminal(m_snapshot.phase)) return false;
            if (targetPath.empty()) return Fail("Transition target path is empty.");
            if (!std::isfinite(options.fadeOutSeconds) || !std::isfinite(options.fadeInSeconds) ||
                options.fadeOutSeconds < 0.0f || options.fadeInSeconds < 0.0f)
                return Fail("Transition durations must be finite and non-negative.");
            if (!IsTerminal(m_snapshot.phase))
                return Fail("A scene transition is already in progress.");
            if (m_snapshot.requestId != 0)
                (void)m_loader.Forget(m_snapshot.requestId);

            const Scene* outgoing = scenes.GetCurrentScene();
            if (outgoing && outgoing->dirty)
            {
                if (!options.outgoingSnapshot.empty())
                {
                    if (!SceneSerializer::Save(*outgoing, options.outgoingSnapshot))
                        return Fail("Outgoing scene snapshot failed; transition was not started.");
                }
                else if (!scenes.GetCurrentPath().empty())
                {
                    if (!scenes.SaveCurrentScene())
                        return Fail("Could not save the outgoing scene; transition was not started.");
                }
                else
                    return Fail("The outgoing scene has unsaved changes and no path. Supply outgoingSnapshot.");
            }
            else if (outgoing && !options.outgoingSnapshot.empty())
            {
                if (!SceneSerializer::Save(*outgoing, options.outgoingSnapshot))
                    return Fail("Outgoing scene snapshot failed; transition was not started.");
            }

            try
            {
                m_scenes = &scenes;
                m_options = options;
                m_elapsed = 0.0f;
                m_outcome = SceneTransitionPhase::Completed;
                m_snapshot = {};
                m_snapshot.phase = SceneTransitionPhase::FadeOut;
                m_snapshot.progress = 0.0f;
                m_snapshot.overlayAlpha = options.fadeOutSeconds == 0.0f ? 1.0f : 0.0f;
                m_snapshot.targetPath = targetPath;
                m_snapshot.terminal = false;
                m_snapshot.requestId = m_loader.Request(targetPath);
                Publish();
                return true;
            }
            catch (const std::exception& exception)
            {
                m_scenes = nullptr;
                return Fail(exception.what());
            }
        }

        // Call once per frame on the same thread that owns SceneManager.
        // Returns true only on the frame that activates the target scene.
        [[nodiscard]] bool Tick(float deltaSeconds)
        {
            std::scoped_lock lock(m_stateMutex);
            if (!CheckOwnerThread()) return false;
            if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
                return Fail("Transition delta time must be finite and non-negative.");
            if (IsTerminal(m_snapshot.phase)) return false;
            if (!m_scenes) return Fail("Transition lost its SceneManager owner.");

            m_elapsed += deltaSeconds;
            if (m_snapshot.phase == SceneTransitionPhase::FadeOut ||
                m_snapshot.phase == SceneTransitionPhase::WaitingForLoad)
            {
                m_snapshot.overlayAlpha = m_options.fadeOutSeconds == 0.0f
                    ? 1.0f : Clamp01(m_elapsed / m_options.fadeOutSeconds);
                m_snapshot.progress = 0.5f * m_snapshot.overlayAlpha;

                AsyncSceneLoadStatus loadStatus;
                if (!m_loader.GetStatus(m_snapshot.requestId, loadStatus))
                    return BeginFadeIn(SceneTransitionPhase::Failed,
                        "Asynchronous scene request disappeared.");

                if (loadStatus.state == AsyncSceneLoadState::Failed)
                    return BeginFadeIn(SceneTransitionPhase::Failed, loadStatus.error);
                if (loadStatus.state == AsyncSceneLoadState::Cancelled)
                    return BeginFadeIn(SceneTransitionPhase::Cancelled, "Scene loading was cancelled.");

                if (m_elapsed < m_options.fadeOutSeconds)
                {
                    m_snapshot.phase = SceneTransitionPhase::FadeOut;
                    Publish();
                    return false;
                }

                m_snapshot.phase = SceneTransitionPhase::WaitingForLoad;
                m_snapshot.overlayAlpha = 1.0f;
                // Pump consumes completed worker failures as well as ready candidates.
                // A failed parser may remain Loading until its future is consumed.
                try
                {
                    (void)m_loader.Pump(*m_scenes, 1);
                }
                catch (const std::exception& exception)
                {
                    if (!m_loader.GetStatus(m_snapshot.requestId, loadStatus))
                        return BeginFadeIn(SceneTransitionPhase::Failed, exception.what());
                    if (loadStatus.state != AsyncSceneLoadState::Active)
                        return BeginFadeIn(SceneTransitionPhase::Failed, exception.what());
                }
                if (!m_loader.GetStatus(m_snapshot.requestId, loadStatus))
                    return BeginFadeIn(SceneTransitionPhase::Failed,
                        "Could not retrieve the scene activation result.");
                if (loadStatus.state == AsyncSceneLoadState::Active)
                {
                    m_elapsed = 0.0f;
                    m_snapshot.phase = SceneTransitionPhase::FadeIn;
                    m_snapshot.progress = 0.5f;
                    Publish();
                    return true;
                }
                if (loadStatus.state == AsyncSceneLoadState::Failed)
                    return BeginFadeIn(SceneTransitionPhase::Failed, loadStatus.error);
                if (loadStatus.state == AsyncSceneLoadState::Cancelled)
                    return BeginFadeIn(SceneTransitionPhase::Cancelled, "Scene loading was cancelled before activation.");
                Publish();
                return false;
            }

            if (m_snapshot.phase == SceneTransitionPhase::FadeIn)
            {
                m_snapshot.overlayAlpha = m_options.fadeInSeconds == 0.0f
                    ? 0.0f : 1.0f - Clamp01(m_elapsed / m_options.fadeInSeconds);
                m_snapshot.progress = 0.5f + 0.5f * (1.0f - m_snapshot.overlayAlpha);
                if (m_elapsed >= m_options.fadeInSeconds)
                {
                    m_snapshot.overlayAlpha = 0.0f;
                    m_snapshot.progress = 1.0f;
                    m_snapshot.phase = m_outcome;
                    m_snapshot.terminal = true;
                    Publish();
                }
                else Publish();
            }
            return false;
        }

        [[nodiscard]] bool Cancel()
        {
            std::scoped_lock lock(m_stateMutex);
            if (!CheckOwnerThread()) return false;
            if (m_snapshot.phase != SceneTransitionPhase::FadeOut &&
                m_snapshot.phase != SceneTransitionPhase::WaitingForLoad)
                return false;
            if (!m_loader.Cancel(m_snapshot.requestId)) return false;
            return BeginFadeIn(SceneTransitionPhase::Cancelled, "Scene transition cancelled.");
        }

        [[nodiscard]] const SceneTransitionSnapshot& GetSnapshot() const noexcept
        {
            // Like SceneManager, this reference is an owner-thread view.
            return m_snapshot;
        }

    private:
        bool CheckOwnerThread() noexcept
        {
            const auto caller = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{}) m_ownerThread = caller;
            return m_ownerThread == caller;
        }

        static float Clamp01(float value) noexcept { return std::clamp(value, 0.0f, 1.0f); }

        static bool IsTerminal(SceneTransitionPhase phase) noexcept
        {
            return phase == SceneTransitionPhase::Idle ||
                phase == SceneTransitionPhase::Completed ||
                phase == SceneTransitionPhase::Failed ||
                phase == SceneTransitionPhase::Cancelled;
        }

        bool Fail(std::string error)
        {
            if (m_snapshot.requestId != 0)
                (void)m_loader.Cancel(m_snapshot.requestId);
            m_snapshot.phase = SceneTransitionPhase::Failed;
            m_snapshot.error = std::move(error);
            m_snapshot.terminal = true;
            m_snapshot.overlayAlpha = 0.0f;
            Publish();
            return false;
        }

        bool BeginFadeIn(SceneTransitionPhase outcome, std::string error)
        {
            m_snapshot.phase = SceneTransitionPhase::FadeIn;
            m_snapshot.error = std::move(error);
            m_snapshot.progress = 0.5f;
            m_snapshot.overlayAlpha = 1.0f;
            m_elapsed = 0.0f;
            m_outcome = outcome;
            Publish();
            return false;
        }

        void Publish() noexcept
        {
            if (!m_events) return;
            try { m_events->Publish(SceneTransitionChangedEvent{m_snapshot}); }
            catch (...) {}
        }

        AsyncSceneLoader m_loader;
        Core::EventBus* m_events = nullptr;
        SceneManager* m_scenes = nullptr;
        SceneTransitionOptions m_options;
        SceneTransitionSnapshot m_snapshot;
        SceneTransitionPhase m_outcome = SceneTransitionPhase::Completed;
        float m_elapsed = 0.0f;
        std::recursive_mutex m_stateMutex;
        std::thread::id m_ownerThread{};
    };
}
