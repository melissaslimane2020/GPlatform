#pragma once

#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>

namespace GPlatform::Runtime
{
    struct FixedTimestepConfig
    {
        double fixedDeltaSeconds = 1.0 / 60.0;
        double maxFrameDeltaSeconds = 0.25;
        std::size_t maxCatchUpSteps = 8;
    };

    struct FixedTimestepResult
    {
        std::size_t fixedSteps = 0;
        double interpolationAlpha = 0.0;
        double droppedSeconds = 0.0;
    };

    // Bounded fixed-step simulation. Rendering is invoked once after zero or more
    // fixed updates; excess whole steps are discarded while preserving the
    // fractional remainder used for interpolation.
    class FixedTimestepLoop final
    {
    public:
        explicit FixedTimestepLoop(FixedTimestepConfig config = {})
            : m_config(config)
        {
            if (!std::isfinite(config.fixedDeltaSeconds) || config.fixedDeltaSeconds <= 0.0 ||
                !std::isfinite(config.maxFrameDeltaSeconds) || config.maxFrameDeltaSeconds <= 0.0 ||
                config.maxCatchUpSteps == 0)
                throw std::invalid_argument("Fixed timestep configuration must be finite and positive");
        }

        template<class Render>
        FixedTimestepResult Advance(double frameDeltaSeconds, Scene::World& world,
            Scene::SystemScheduler& scheduler, Input::InputSystem& input, Render&& render)
        {
            input.SetActiveContext(Input::InputContext::Game);
            if (!std::isfinite(frameDeltaSeconds) || frameDeltaSeconds < 0.0)
                frameDeltaSeconds = 0.0;

            FixedTimestepResult result{};
            const double acceptedDelta = (std::min)(frameDeltaSeconds, m_config.maxFrameDeltaSeconds);
            result.droppedSeconds = frameDeltaSeconds - acceptedDelta;
            m_accumulator += acceptedDelta;

            while (m_accumulator + m_epsilon >= m_config.fixedDeltaSeconds &&
                result.fixedSteps < m_config.maxCatchUpSteps)
            {
                scheduler.Update(world, static_cast<float>(m_config.fixedDeltaSeconds), input);
                m_accumulator -= m_config.fixedDeltaSeconds;
                if (m_accumulator < 0.0 && m_accumulator > -m_epsilon) m_accumulator = 0.0;
                ++result.fixedSteps;
                // Press/release edges and pointer deltas are consumed once by
                // the first simulation tick, never repeated across catch-up ticks.
                input.EndFrame();
            }

            if (m_accumulator >= m_config.fixedDeltaSeconds)
            {
                const double retained = std::fmod(m_accumulator, m_config.fixedDeltaSeconds);
                result.droppedSeconds += m_accumulator - retained;
                m_accumulator = retained;
            }

            result.interpolationAlpha = (std::clamp)(m_accumulator / m_config.fixedDeltaSeconds, 0.0, 1.0);
            std::invoke(std::forward<Render>(render), result.interpolationAlpha);
            return result;
        }

        [[nodiscard]] double GetAccumulatorSeconds() const noexcept { return m_accumulator; }
        [[nodiscard]] double GetFixedDeltaSeconds() const noexcept { return m_config.fixedDeltaSeconds; }
        void Reset() noexcept { m_accumulator = 0.0; }

    private:
        static constexpr double m_epsilon = 1.0e-10;
        FixedTimestepConfig m_config;
        double m_accumulator = 0.0;
    };
}
