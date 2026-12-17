#pragma once

#include "GPlatform/Player/PlayerHost.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"

#include <memory>

namespace GPlatform::Subsystems::Integrations
{
    struct PlayerSubsystemOptions
    {
        HINSTANCE instance = nullptr;
        int showCommand = SW_SHOW;
        std::shared_ptr<Runtime::GameRuntime> runtime;
        std::shared_ptr<Input::InputSystem> input;
        SubsystemId runtimeSubsystemId{"game.runtime"};
        SubsystemId id{"player.host"};
    };

    // Registers a subsystem that owns a real PlayerHost session. The descriptor
    // retains shared ownership until its shutdown callback has completed.
    class PlayerSubsystemAdapter final
    {
    public:
        [[nodiscard]] static Result<void> Register(
            SubsystemRegistry& registry,
            std::shared_ptr<Player::PlayerHost> host,
            PlayerSubsystemOptions options);

        // Non-blocking frame entry point for the application's main loop.
        [[nodiscard]] static Result<void> PumpFrame(Player::PlayerHost& host, double deltaSeconds);
    };
}
