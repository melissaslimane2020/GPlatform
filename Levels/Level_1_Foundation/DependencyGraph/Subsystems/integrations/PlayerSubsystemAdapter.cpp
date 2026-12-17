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

        std::string ToUtf8(const std::wstring& value)
        {
            if (value.empty()) return {};
            const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (size <= 0) return "PlayerHost reported an unreadable platform error.";
            std::string result(static_cast<std::size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                result.data(), size, nullptr, nullptr);
            return result;
        }
    }

    Result<void> PlayerSubsystemAdapter::Register(
        SubsystemRegistry& registry,
        std::shared_ptr<Player::PlayerHost> host,
        PlayerSubsystemOptions options)
    {
        if (!host || !options.instance || !options.runtime || !options.input ||
            host->RuntimeHandle() != options.runtime || host->InputHandle() != options.input ||
            !options.id.valid() || !options.runtimeSubsystemId.valid())
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument,
                "Player adapter requires the host's exact shared Runtime/Input services, HINSTANCE and valid subsystem IDs.",
                options.id));

        SubsystemDescriptor descriptor;
        descriptor.id = options.id;
        descriptor.version = {1, 0, 0};
        descriptor.description = "Owns the native player surface and drives the shared GameRuntime.";
        descriptor.dependencies.push_back(SubsystemDependency{
            options.runtimeSubsystemId, DependencyKind::Required, std::nullopt, std::nullopt});

        descriptor.lifecycle.initialize = [host, options]() -> Result<void>
        {
            if (!host->Initialize(options.instance, options.showCommand))
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    host->LastError().empty() ? "PlayerHost initialization failed." :
                        ToUtf8(host->LastError()),
                    options.id));
            return Result<void>::Success();
        };

        descriptor.lifecycle.start = [host, id = options.id]() -> Result<void>
        {
            if (!host->Start())
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    host->LastError().empty() ? "PlayerHost start failed." :
                        ToUtf8(host->LastError()),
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
                    ToUtf8(host.LastError()),
                SubsystemId{"player.host"}));
        return Result<void>::Success();
    }
}
