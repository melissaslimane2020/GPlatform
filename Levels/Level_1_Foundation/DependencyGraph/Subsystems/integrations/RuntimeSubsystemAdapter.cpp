#include "RuntimeSubsystemAdapter.hpp"

#include <utility>

namespace GPlatform::Subsystems::Integrations
{
    namespace
    {
        SubsystemError AdapterError(ErrorCode code, std::string message, const SubsystemId& id)
        {
            return SubsystemError{code, std::move(message), id.value};
        }

        bool LoadRuntimeContent(Runtime::GameRuntime& runtime, const std::filesystem::path& path)
        {
            if (path.extension() == L".gproj") return runtime.LoadProject(path);
            if (path.extension() == L".gscene") return runtime.LoadScene(path);
            return false;
        }
    }

    Result<void> RuntimeSubsystemAdapter::Register(
        SubsystemRegistry& registry,
        std::shared_ptr<Runtime::GameRuntime> runtime,
        std::shared_ptr<Input::InputSystem> input,
        RuntimeSubsystemOptions options)
    {
        if (!runtime || !input || options.contentPath.empty() || !options.id.valid())
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument,
                "Runtime adapter requires owned GameRuntime and InputSystem instances, a content path and a valid subsystem ID.",
                options.id));

        SubsystemDescriptor descriptor;
        descriptor.id = options.id;
        descriptor.version = {1, 0, 0};
        descriptor.description = "Owns and drives the editor-independent GameRuntime facade.";

        descriptor.lifecycle.initialize = [runtime, input, options]() -> Result<void>
        {
            if (!runtime->Initialize(options.configurationPath, options.profile))
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    runtime->GetLastError().empty() ? "GameRuntime initialization failed." : runtime->GetLastError(),
                    options.id));

            if (!LoadRuntimeContent(*runtime, options.contentPath))
            {
                const std::string error = runtime->GetLastError().empty()
                    ? "Runtime content must be a valid .gproj or .gscene file."
                    : runtime->GetLastError();
                runtime->Shutdown();
                return Result<void>::Failure(AdapterError(ErrorCode::CallbackFailed, error, options.id));
            }
            (void)input;
            return Result<void>::Success();
        };

        descriptor.lifecycle.start = [runtime, input, id = options.id]() -> Result<void>
        {
            if (!runtime->Start(*input))
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed,
                    runtime->GetLastError().empty() ? "GameRuntime start failed." : runtime->GetLastError(),
                    id));
            return Result<void>::Success();
        };

        descriptor.lifecycle.stop = [runtime]() { runtime->Stop(); };
        descriptor.lifecycle.shutdown = [runtime]() { runtime->Shutdown(); };
        return registry.Register(std::move(descriptor));
    }
}
