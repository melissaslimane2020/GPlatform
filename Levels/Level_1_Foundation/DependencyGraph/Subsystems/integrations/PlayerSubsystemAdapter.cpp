#include "PlayerSubsystemAdapter.hpp"

#include <cmath>
#include <utility>

namespace GPlatform::Subsystems::Integrations
{
    namespace
    {
        SubsystemError AdapterError(ErrorCode code, std::string message, const SubsystemId& id)
        {
            return SubsystemError{code, std::move(message), id.value};
        }
    }

    Result<void> PlayerSubsystemAdapter::Register(
        SubsystemRegistry& registry,
        std::shared_ptr<Player::PlayerHost> host,
        PlayerSubsystemOptions options)
    {
        if (!host || !options.instance || options.contentPath.empty() || !options.id.valid())
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument,
                "Player adapter requires an owned host, HINSTANCE, content path and valid subsystem ID.",
                options.id));

        SubsystemDescriptor descriptor;
        descriptor.id = options.id;
        descriptor.version = {1, 0, 0};
        descriptor.description = "Owns and drives a native GPlatform PlayerHost session.";

        descriptor.lifecycle.initialize = [host, options]() -> Result<void>
        {
            if (!host->Initialize(options.instance, options.showCommand, options.contentPath))
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    host->LastError().empty() ? "PlayerHost initialization failed." :
                        std::string(host->LastError().begin(), host->LastError().end()),
                    options.id));
            return Result<void>::Success();
        };

        descriptor.lifecycle.start = [host, id = options.id]() -> Result<void>
        {
            if (!host->Start())
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    host->LastError().empty() ? "PlayerHost start failed." :
                        std::string(host->LastError().begin(), host->LastError().end()),
                    id));
            return Result<void>::Success();
        };

        descriptor.lifecycle.stop = [host]() { host->Stop(); };
        descriptor.lifecycle.shutdown = [host]() { host->Shutdown(); };
        return registry.Register(std::move(descriptor));
    }

    Result<void> PlayerSubsystemAdapter::PumpFrame(Player::PlayerHost& host, double deltaSeconds)
    {
        if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0)
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument, "Frame delta must be finite and non-negative.",
                SubsystemId{"player.host"}));
        if (!host.PumpFrame(deltaSeconds))
            return Result<void>::Failure(AdapterError(
                ErrorCode::CallbackFailed,
                host.LastError().empty() ? "PlayerHost did not advance a frame." :
                    std::string(host.LastError().begin(), host.LastError().end()),
                SubsystemId{"player.host"}));
        return Result<void>::Success();
    }
}
