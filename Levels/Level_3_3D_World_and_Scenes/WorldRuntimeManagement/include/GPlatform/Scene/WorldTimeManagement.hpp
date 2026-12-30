#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/MultiWorldManager.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct WorldTimeConfig
    {
        double fixedDeltaSeconds = 1.0 / 60.0;
        double maxFrameDeltaSeconds = 0.25;
        std::size_t maxCatchUpSteps = 8;
    };

    struct WorldTimeSnapshot
    {
        double elapsedSeconds = 0.0;
        double accumulatorSeconds = 0.0;
        double lastFrameDeltaSeconds = 0.0;
        double droppedSeconds = 0.0;
        double interpolationAlpha = 0.0;
        double timeScale = 1.0;
        std::uint64_t simulationTicks = 0;
        std::uint64_t droppedStepCount = 0;
        bool paused = false;
    };

    struct WorldTimeAdvancedEvent
    {
        std::string worldId;
        double elapsedSeconds = 0.0;
        double fixedDeltaSeconds = 0.0;
        std::uint64_t simulationTick = 0;
    };

    struct WorldTimeFrameEvent
    {
        std::string worldId;
        double acceptedDeltaSeconds = 0.0;
        double droppedSeconds = 0.0;
        std::size_t fixedSteps = 0;
        double interpolationAlpha = 0.0;
    };

    struct WorldTimeAdvanceResult
    {
        std::size_t fixedSteps = 0;
        double acceptedDeltaSeconds = 0.0;
        double interpolationAlpha = 0.0;
        double droppedSeconds = 0.0;
    };

    // Owns deterministic, bounded fixed-step clocks for worlds managed by
    // MultiWorldManager. Each world has an independent accumulator and clock.
    // Calls are intentionally single-thread-affine, like the ECS scheduler.
    class WorldTimeManagement final
    {
    public:
        explicit WorldTimeManagement(MultiWorldManager& worlds) noexcept : m_worlds(worlds) {}

        [[nodiscard]] bool AttachWorld(const std::string& worldId,
            WorldTimeConfig config = {}, std::string* error = nullptr)
        {
            if (m_advancing) return Fail(error, "World clocks cannot be attached during simulation advancement.");
            if (!m_worlds.ContainsWorld(worldId))
                return Fail(error, "Cannot attach a clock to an unknown world.");
            if (!ValidConfig(config))
                return Fail(error, "World time configuration must contain finite positive values and a non-zero catch-up limit.");
            if (m_clocks.find(worldId) != m_clocks.end())
                return Fail(error, "A time controller is already attached to this world.");
            Clock clock;
            clock.config = config;
            m_clocks.emplace(worldId, clock);
            // The time controller is the sole time-scale authority while attached.
            if (!m_worlds.SetTimeScale(worldId, 1.0f, error))
            {
                m_clocks.erase(worldId);
                return false;
            }
            ClearError();
            return true;
        }

        [[nodiscard]] bool DetachWorld(const std::string& worldId, std::string* error = nullptr)
        {
            if (m_advancing) return Fail(error, "World clocks cannot be detached during simulation advancement.");
            const auto found = m_clocks.find(worldId);
            if (found == m_clocks.end()) return Fail(error, "No time controller is attached to this world.");
            m_clocks.erase(found);
            ClearError();
            return true;
        }

        [[nodiscard]] bool SetTimeScale(const std::string& worldId, double scale,
            std::string* error = nullptr)
        {
            if (m_advancing) return Fail(error, "World time settings cannot change during simulation advancement.");
            Clock* clock = Find(worldId);
            if (!clock) return Fail(error, "No time controller is attached to this world.");
            if (!std::isfinite(scale) || scale < 0.0 ||
                scale > static_cast<double>((std::numeric_limits<float>::max)()))
                return Fail(error, "World time scale must be finite, non-negative and representable.");
            clock->state.timeScale = scale;
            ClearError();
            return true;
        }

        [[nodiscard]] bool SetPaused(const std::string& worldId, bool paused,
            std::string* error = nullptr)
        {
            if (m_advancing) return Fail(error, "World pause state cannot change during simulation advancement.");
            Clock* clock = Find(worldId);
            if (!clock) return Fail(error, "No time controller is attached to this world.");
            const auto* lifecycle = m_worlds.GetLifecycle(worldId);
            if (!lifecycle) return Fail(error, "The world was destroyed while its clock remained attached.");
            const auto state = lifecycle->State();
            if (paused)
            {
                if (state == WorldLifecycleState::Running && !m_worlds.PauseWorld(worldId, error))
                    return false;
                if (state != WorldLifecycleState::Running && state != WorldLifecycleState::Paused)
                    return Fail(error, "Only a running or paused world can change its time pause state.");
            }
            else
            {
                if (state == WorldLifecycleState::Paused && !m_worlds.ResumeWorld(worldId, error))
                    return false;
                if (state != WorldLifecycleState::Running && state != WorldLifecycleState::Paused)
                    return Fail(error, "Only a running or paused world can change its time pause state.");
            }
            clock->state.paused = paused;
            if (paused) clock->state.accumulatorSeconds = 0.0;
            ClearError();
            return true;
        }

        [[nodiscard]] bool ResetClock(const std::string& worldId, std::string* error = nullptr)
        {
            if (m_advancing) return Fail(error, "World clocks cannot be reset during simulation advancement.");
            Clock* clock = Find(worldId);
            if (!clock) return Fail(error, "No time controller is attached to this world.");
            const double scale = clock->state.timeScale;
            const bool paused = clock->state.paused;
            clock->state = {};
            clock->state.timeScale = scale;
            clock->state.paused = paused;
            ClearError();
            return true;
        }

        [[nodiscard]] bool AdvanceWorld(const std::string& worldId, double frameDeltaSeconds,
            WorldTimeAdvanceResult* result = nullptr, std::string* error = nullptr)
        {
            Clock* clock = Find(worldId);
            if (!clock) return Fail(error, "No time controller is attached to this world.");
            if (!std::isfinite(frameDeltaSeconds) || frameDeltaSeconds < 0.0)
                return Fail(error, "Frame delta must be finite and non-negative.");
            if (m_advancing) return Fail(error, "Recursive world time advancement is not allowed.");
            if (!m_worlds.ContainsWorld(worldId))
                return Fail(error, "The world was destroyed while its clock remained attached.");
            if (!m_worlds.SetTimeScale(worldId, 1.0f, error))
                return Fail(error, error ? *error : "Could not normalize the legacy world time scale.");

            WorldTimeAdvanceResult frame{};
            clock->state.lastFrameDeltaSeconds = frameDeltaSeconds;
            if (clock->state.paused || !m_worlds.GetLifecycle(worldId) ||
                m_worlds.GetLifecycle(worldId)->State() != WorldLifecycleState::Running)
            {
                clock->state.interpolationAlpha = 0.0;
                if (result) *result = frame;
                PublishFrame(worldId, frame);
                ClearError();
                return true;
            }

            const double accepted = (std::min)(frameDeltaSeconds, clock->config.maxFrameDeltaSeconds);
            const double scaledAccepted = accepted * clock->state.timeScale;
            frame.acceptedDeltaSeconds = scaledAccepted;
            frame.droppedSeconds = (frameDeltaSeconds - accepted) * clock->state.timeScale;
            if (!std::isfinite(scaledAccepted) ||
                !std::isfinite(clock->state.accumulatorSeconds + scaledAccepted))
                return Fail(error, "Scaled frame delta exceeds the supported world-time range.");

            if (!std::isfinite(frame.droppedSeconds))
                return Fail(error, "Dropped world time exceeds the supported range.");
            clock->state.droppedSeconds += frame.droppedSeconds;
            clock->state.accumulatorSeconds += scaledAccepted;
            m_advancing = true;
            struct AdvanceGuard { bool& flag; ~AdvanceGuard() { flag = false; } } guard{m_advancing};

            while (clock->state.accumulatorSeconds + Epsilon >= clock->config.fixedDeltaSeconds &&
                frame.fixedSteps < clock->config.maxCatchUpSteps)
            {
                if (clock->state.simulationTicks == (std::numeric_limits<std::uint64_t>::max)())
                    return Fail(error, "World simulation tick counter is exhausted.");
                const double nextElapsed = clock->state.elapsedSeconds + clock->config.fixedDeltaSeconds;
                if (!std::isfinite(nextElapsed) ||
                    !m_worlds.TickWorld(worldId, static_cast<float>(clock->config.fixedDeltaSeconds), error))
                {
                    if (error && error->empty()) *error = m_worlds.LastError().empty()
                        ? "World simulation tick failed." : m_worlds.LastError();
                    return Fail(error, error ? *error : "World simulation tick failed.");
                }
                clock->state.elapsedSeconds = nextElapsed;
                clock->state.accumulatorSeconds -= clock->config.fixedDeltaSeconds;
                if (clock->state.accumulatorSeconds < 0.0 &&
                    clock->state.accumulatorSeconds > -Epsilon)
                    clock->state.accumulatorSeconds = 0.0;
                ++clock->state.simulationTicks;
                ++frame.fixedSteps;
                PublishStep(worldId, *clock);
            }

            if (clock->state.accumulatorSeconds >= clock->config.fixedDeltaSeconds)
            {
                const double retained = std::fmod(clock->state.accumulatorSeconds,
                    clock->config.fixedDeltaSeconds);
                const double discarded = clock->state.accumulatorSeconds - retained;
                frame.droppedSeconds += discarded;
                clock->state.droppedSeconds += discarded;
                clock->state.droppedStepCount += static_cast<std::uint64_t>(
                    std::floor(discarded / clock->config.fixedDeltaSeconds));
                clock->state.accumulatorSeconds = retained;
            }

            frame.interpolationAlpha = (std::clamp)(
                clock->state.accumulatorSeconds / clock->config.fixedDeltaSeconds, 0.0, 1.0);
            clock->state.interpolationAlpha = frame.interpolationAlpha;
            if (result) *result = frame;
            PublishFrame(worldId, frame);
            ClearError();
            return true;
        }

        [[nodiscard]] bool AdvanceAll(double frameDeltaSeconds, std::string* error = nullptr)
        {
            if (!std::isfinite(frameDeltaSeconds) || frameDeltaSeconds < 0.0)
                return Fail(error, "Frame delta must be finite and non-negative.");
            std::vector<std::string> ids;
            ids.reserve(m_clocks.size());
            for (const auto& [id, clock] : m_clocks) { (void)clock; ids.push_back(id); }
            bool success = true;
            std::string failures;
            for (const auto& id : ids)
            {
                std::string reason;
                if (!AdvanceWorld(id, frameDeltaSeconds, nullptr, &reason))
                {
                    success = false;
                    if (!failures.empty()) failures += "; ";
                    failures += id + ": " + reason;
                }
            }
            if (!success) return Fail(error, failures);
            ClearError();
            return true;
        }

        [[nodiscard]] bool GetSnapshot(const std::string& worldId,
            WorldTimeSnapshot& snapshot) const noexcept
        {
            const Clock* clock = Find(worldId);
            if (!clock) return false;
            snapshot = clock->state;
            return true;
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }
        [[nodiscard]] std::size_t AttachedWorldCount() const noexcept { return m_clocks.size(); }

    private:
        static constexpr double Epsilon = 1.0e-10;
        struct Clock { WorldTimeConfig config{}; WorldTimeSnapshot state{}; };
        MultiWorldManager& m_worlds;
        std::map<std::string, Clock> m_clocks;
        std::string m_lastError;
        bool m_advancing = false;

        static bool ValidConfig(const WorldTimeConfig& config) noexcept
        {
            const float fixedAsFloat = static_cast<float>(config.fixedDeltaSeconds);
            return std::isfinite(config.fixedDeltaSeconds) && config.fixedDeltaSeconds > 0.0 &&
                std::isfinite(fixedAsFloat) && fixedAsFloat > 0.0f &&
                std::isfinite(config.maxFrameDeltaSeconds) && config.maxFrameDeltaSeconds > 0.0 &&
                config.maxCatchUpSteps > 0;
        }
        Clock* Find(const std::string& id) noexcept
        {
            const auto found = m_clocks.find(id);
            return found == m_clocks.end() ? nullptr : &found->second;
        }
        const Clock* Find(const std::string& id) const noexcept
        {
            const auto found = m_clocks.find(id);
            return found == m_clocks.end() ? nullptr : &found->second;
        }
        void PublishStep(const std::string& id, const Clock& clock) noexcept
        {
            if (auto* events = m_worlds.GetEventBus(id))
                try { events->Publish(WorldTimeAdvancedEvent{id, clock.state.elapsedSeconds,
                    clock.config.fixedDeltaSeconds, clock.state.simulationTicks}); } catch (...) {}
        }
        void PublishFrame(const std::string& id, const WorldTimeAdvanceResult& result) noexcept
        {
            if (auto* events = m_worlds.GetEventBus(id))
                try { events->Publish(WorldTimeFrameEvent{id, result.acceptedDeltaSeconds,
                    result.droppedSeconds, result.fixedSteps, result.interpolationAlpha}); } catch (...) {}
        }
        bool Fail(std::string* output, std::string message)
        {
            m_lastError = std::move(message);
            if (output) *output = m_lastError;
            return false;
        }
        void ClearError() noexcept { m_lastError.clear(); }
    };
}
