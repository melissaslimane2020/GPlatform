#include "RuntimeSubsystemAdapter.hpp"

#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"

#include <chrono>
#include <cstdint>
#include <exception>
#include <system_error>
#include <utility>

namespace GPlatform::Subsystems::Integrations
{
    namespace
    {
        SubsystemError AdapterError(ErrorCode code, std::string message, const SubsystemId& id)
        {
            return SubsystemError{code, std::move(message), id.value};
        }

        bool LoadRuntimeContent(Runtime::GameRuntime& runtime,
            const std::filesystem::path& requestedPath,
            std::filesystem::path& extractedRoot,
            std::string& error)
        {
            auto contentPath = requestedPath;
            if (contentPath.extension() == L".gpack")
            {
                extractedRoot = std::filesystem::temp_directory_path() /
                    (L"GPlatformRuntimeAdapter-" +
                        std::to_wstring(reinterpret_cast<std::uintptr_t>(&runtime)) + L"-" +
                        std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
                if (!Project::AssetCooker::ExtractPackage(contentPath, extractedRoot, &error))
                    return false;
                if (!Project::ProjectExportService::VerifyEmbeddedManifest(extractedRoot, &error))
                    return false;
                contentPath = extractedRoot / L"Project.gproj";
            }

            if (contentPath.extension() == L".gproj") return runtime.LoadProject(contentPath);
            if (contentPath.extension() == L".gscene") return runtime.LoadScene(contentPath);
            error = "Runtime content must be a .gproj, .gscene or .gpack file.";
            return false;
        }

        void RemoveExtractedContent(const std::shared_ptr<std::filesystem::path>& root) noexcept
        {
            if (!root || root->empty()) return;
            std::error_code cleanupError;
            std::filesystem::remove_all(*root, cleanupError);
            root->clear();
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

        auto extractedRoot = std::make_shared<std::filesystem::path>();
        SubsystemDescriptor descriptor;
        descriptor.id = options.id;
        descriptor.version = {1, 0, 0};
        descriptor.description = "Owns and drives the editor-independent GameRuntime facade.";

        descriptor.lifecycle.initialize = [runtime, input, options, extractedRoot]() -> Result<void>
        {
            try
            {
                if (!runtime->Initialize(options.configurationPath, options.profile))
                {
                    const std::string error = runtime->GetLastError().empty()
                        ? "GameRuntime initialization failed." : runtime->GetLastError();
                    runtime->Shutdown();
                    return Result<void>::Failure(AdapterError(ErrorCode::CallbackFailed, error, options.id));
                }

                std::string contentError;
                if (!LoadRuntimeContent(*runtime, options.contentPath, *extractedRoot, contentError))
                {
                    const std::string error = !contentError.empty() ? contentError :
                        (runtime->GetLastError().empty() ? "Runtime content could not be loaded." : runtime->GetLastError());
                    runtime->Shutdown();
                    RemoveExtractedContent(extractedRoot);
                    return Result<void>::Failure(AdapterError(ErrorCode::CallbackFailed, error, options.id));
                }
                (void)input;
                return Result<void>::Success();
            }
            catch (const std::exception& exception)
            {
                runtime->Shutdown();
                RemoveExtractedContent(extractedRoot);
                return Result<void>::Failure(AdapterError(ErrorCode::CallbackFailed, exception.what(), options.id));
            }
            catch (...)
            {
                runtime->Shutdown();
                RemoveExtractedContent(extractedRoot);
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed, "Unexpected exception while initializing GameRuntime.", options.id));
            }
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
        descriptor.lifecycle.shutdown = [runtime, extractedRoot]()
        {
            runtime->Shutdown();
            RemoveExtractedContent(extractedRoot);
        };
        return registry.Register(std::move(descriptor));
    }
}
