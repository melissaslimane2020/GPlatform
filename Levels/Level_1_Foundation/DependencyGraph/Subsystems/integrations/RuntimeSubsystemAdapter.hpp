#pragma once

#include "GPlatform/Runtime/GameRuntime.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"

#include <filesystem>
#include <memory>
#include <utility>

namespace GPlatform::Subsystems::Integrations
{
    struct RuntimeSubsystemOptions
    {
        std::filesystem::path configurationPath;
        std::filesystem::path contentPath;
        Core::ConfigurationProfile profile = Core::ConfigurationProfile::Player;
        SubsystemId id{"game.runtime"};
    };

    // Owns the runtime facade and input context for a real loaded project/scene.
    class RuntimeSubsystemAdapter final
    {
    public:
        [[nodiscard]] static Result<void> Register(
            SubsystemRegistry& registry,
            std::shared_ptr<Runtime::GameRuntime> runtime,
            std::shared_ptr<Input::InputSystem> input,
            RuntimeSubsystemOptions options);

        template<class ProcessInput, class Render>
        [[nodiscard]] static Runtime::FrameExecutionResult TickFrame(
            Runtime::GameRuntime& runtime,
            double deltaSeconds,
            ProcessInput&& processInput,
            Render&& render)
        {
            return runtime.TickFrame(deltaSeconds,
                std::forward<ProcessInput>(processInput),
                std::forward<Render>(render));
        }
    };
}
