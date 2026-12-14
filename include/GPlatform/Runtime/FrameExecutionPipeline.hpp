#pragma once

#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Runtime/FixedTimestepLoop.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

namespace GPlatform::Runtime
{
    enum class FramePhase : std::uint8_t
    {
        Idle,
        Input,
        Update,
        ParallelTasks,
        Simulation,
        Render,
        Complete,
        Failed
    };

    struct FrameExecutionResult
    {
        FixedTimestepResult timing{};
        Core::RuntimeTaskRunReport parallelTasks{};
        std::uint64_t frameIndex = 0;
        FramePhase failedPhase = FramePhase::Idle;
        bool completed = false;
        std::string error;
    };

    // Owns the complete game-frame order. Optional parallel tasks execute after
    // frame update and before fixed-step simulation; the coordinator enforces
    // explicit dependencies and declared shared-resource hazards.
    class FrameExecutionPipeline final
    {
    public:
        explicit FrameExecutionPipeline(FixedTimestepConfig config = {})
            : m_config(config), m_fixedLoop(config) {}

        FrameExecutionPipeline(const FrameExecutionPipeline&) = delete;
        FrameExecutionPipeline& operator=(const FrameExecutionPipeline&) = delete;

        template<class ProcessInput, class Update, class Render>
        [[nodiscard]] FrameExecutionResult Execute(double frameDeltaSeconds,
            Scene::World& world, Scene::SystemScheduler& scheduler,
            Input::InputSystem& input, ProcessInput&& processInput,
            Update&& update, Render&& render,
            Core::RuntimeTaskCoordinator* taskCoordinator = nullptr,
            Core::JobSystem* jobSystem = nullptr)
        {
            FrameExecutionResult result{};
            if (m_executing)
            {
                result.failedPhase = FramePhase::Failed;
                result.error = "Frame execution is not reentrant.";
                return result;
            }

            m_executing = true;
            struct ExecutionGuard
            {
                bool& executing;
                ~ExecutionGuard() { executing = false; }
            } guard{m_executing};

            const double safeDelta = std::isfinite(frameDeltaSeconds) && frameDeltaSeconds >= 0.0
                ? frameDeltaSeconds : 0.0;
            const double acceptedDelta = (std::min)(safeDelta, m_config.maxFrameDeltaSeconds);

            try
            {
                m_currentPhase = FramePhase::Input;
                input.SetActiveContext(Input::InputContext::Game);
                if (!std::invoke(std::forward<ProcessInput>(processInput), input))
                {
                    m_currentPhase = FramePhase::Idle;
                    result.frameIndex = m_frameCount;
                    result.error = "Frame cancelled by the input phase.";
                    return result;
                }

                m_currentPhase = FramePhase::Update;
                std::invoke(std::forward<Update>(update), acceptedDelta);

                if ((taskCoordinator == nullptr) != (jobSystem == nullptr))
                    throw std::invalid_argument("Parallel frame execution requires both a task coordinator and a JobSystem.");

                if (taskCoordinator)
                {
                    m_currentPhase = FramePhase::ParallelTasks;
                    result.parallelTasks = taskCoordinator->Execute(*jobSystem);
                }

                m_currentPhase = FramePhase::Simulation;
                result.timing = m_fixedLoop.Advance(safeDelta, world, scheduler, input,
                    [this, &render](double interpolationAlpha)
                    {
                        m_currentPhase = FramePhase::Render;
                        std::invoke(std::forward<Render>(render), interpolationAlpha);
                    });

                ++m_frameCount;
                result.frameIndex = m_frameCount;
                result.completed = true;
                m_currentPhase = FramePhase::Complete;
                return result;
            }
            catch (const std::exception& exception)
            {
                result.failedPhase = m_currentPhase;
                result.error = exception.what();
            }
            catch (...)
            {
                result.failedPhase = m_currentPhase;
                result.error = "Unknown exception during frame execution.";
            }

            m_currentPhase = FramePhase::Failed;
            return result;
        }

        [[nodiscard]] FramePhase GetCurrentPhase() const noexcept { return m_currentPhase; }
        [[nodiscard]] std::uint64_t GetFrameCount() const noexcept { return m_frameCount; }
        [[nodiscard]] bool IsExecuting() const noexcept { return m_executing; }
        [[nodiscard]] double GetAccumulatorSeconds() const noexcept
        {
            return m_fixedLoop.GetAccumulatorSeconds();
        }

        void Reset() noexcept
        {
            if (m_executing) return;
            m_fixedLoop.Reset();
            m_frameCount = 0;
            m_currentPhase = FramePhase::Idle;
        }

    private:
        FixedTimestepConfig m_config;
        FixedTimestepLoop m_fixedLoop;
        std::uint64_t m_frameCount = 0;
        FramePhase m_currentPhase = FramePhase::Idle;
        bool m_executing = false;
    };
}
