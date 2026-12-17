#include "CookerSubsystemAdapter.hpp"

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

        CookerJobState ConvertState(Project::ExportJobStatus status)
        {
            switch (status)
            {
            case Project::ExportJobStatus::Queued:
            case Project::ExportJobStatus::Validating:
            case Project::ExportJobStatus::ResolvingDependencies:
            case Project::ExportJobStatus::Cooking:
                return CookerJobState::Running;
            case Project::ExportJobStatus::Completed:
                return CookerJobState::Succeeded;
            case Project::ExportJobStatus::Failed:
                return CookerJobState::Failed;
            case Project::ExportJobStatus::Cancelled:
                return CookerJobState::Cancelled;
            case Project::ExportJobStatus::Idle:
            default:
                return CookerJobState::Ready;
            }
        }
    }

    bool CookerJob::Initialize()
    {
        std::lock_guard lock(mutex_);
        if (initialized_ || shutdown_)
        {
            error_ = "Cooker job cannot be initialized in its current state.";
            return false;
        }
        if (!options_.id.valid() || options_.manifestPath.empty() ||
            options_.packagePath.empty() || options_.manifestPath == options_.packagePath ||
            options_.manifestPath.extension() != L".gproj" ||
            options_.packagePath.extension() != L".gpack")
        {
            error_ = "Cooker job requires a valid subsystem ID, a .gproj manifest and a distinct .gpack output path.";
            return false;
        }

        std::error_code filesystemError;
        if (!std::filesystem::is_regular_file(options_.manifestPath, filesystemError) || filesystemError)
        {
            error_ = filesystemError ? filesystemError.message() : "Project manifest does not exist.";
            return false;
        }

        const auto parent = options_.packagePath.parent_path();
        if (!parent.empty())
        {
            std::filesystem::create_directories(parent, filesystemError);
            if (filesystemError)
            {
                error_ = "Could not create package output directory: " + filesystemError.message();
                return false;
            }
        }

        initialized_ = true;
        error_.clear();
        return true;
    }

    bool CookerJob::Start()
    {
        std::lock_guard lock(mutex_);
        if (!initialized_ || started_ || shutdown_)
        {
            error_ = "Cooker job must be initialized exactly once before Start.";
            return false;
        }
        try
        {
            if (!exportService_.StartExport(options_.manifestPath, options_.packagePath))
            {
                const auto snapshot = exportService_.Snapshot();
                error_ = snapshot.error.empty() ? "ProjectExportService rejected the export request." : snapshot.error;
                return false;
            }
            started_ = true;
            error_.clear();
            return true;
        }
        catch (const std::exception& exception)
        {
            error_ = exception.what();
            return false;
        }
        catch (...)
        {
            error_ = "Unexpected exception while starting ProjectExportService.";
            return false;
        }
    }

    void CookerJob::Stop() noexcept
    {
        bool shouldWait = false;
        {
            std::lock_guard lock(mutex_);
            shouldWait = started_ && !shutdown_;
        }
        if (shouldWait)
        {
            exportService_.Cancel();
            exportService_.Wait();
        }
    }

    void CookerJob::Shutdown() noexcept
    {
        Stop();
        std::lock_guard lock(mutex_);
        shutdown_ = true;
    }

    CookerJobSnapshot CookerJob::Snapshot() const
    {
        bool initialized = false;
        bool started = false;
        bool shutdown = false;
        std::string error;
        {
            std::lock_guard lock(mutex_);
            initialized = initialized_;
            started = started_;
            shutdown = shutdown_;
            error = error_;
        }

        if (shutdown) return {CookerJobState::Shutdown, 0.0, "Cooker job shut down.", error};
        if (!error.empty() && !started) return {CookerJobState::Failed, 0.0, error, error};
        if (!initialized) return {CookerJobState::Created, 0.0, {}, error};
        if (!started) return {CookerJobState::Ready, 0.0, "Cooker job ready.", error};

        const auto exportSnapshot = exportService_.Snapshot();
        return {
            ConvertState(exportSnapshot.status),
            exportSnapshot.progress,
            exportSnapshot.message,
            exportSnapshot.error
        };
    }

    Result<void> CookerSubsystemAdapter::Register(
        SubsystemRegistry& registry,
        std::shared_ptr<CookerJob> job)
    {
        if (!job)
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument, "Cooker adapter requires an owned CookerJob.",
                SubsystemId{"project.cooker"}));

        if (!job->Id().valid())
            return Result<void>::Failure(AdapterError(
                ErrorCode::InvalidArgument, "Cooker job has an invalid subsystem ID.", job->Id()));

        SubsystemDescriptor descriptor;
        descriptor.id = job->Id();
        descriptor.version = {1, 0, 0};
        descriptor.description = "Owns the dependency-aware asynchronous ProjectExportService workflow.";
        descriptor.lifecycle.initialize = [job, id = descriptor.id]() -> Result<void>
        {
            if (!job->Initialize())
            {
                const auto snapshot = job->Snapshot();
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed, snapshot.error, id));
            }
            return Result<void>::Success();
        };
        descriptor.lifecycle.start = [job, id = descriptor.id]() -> Result<void>
        {
            if (!job->Start())
            {
                const auto snapshot = job->Snapshot();
                return Result<void>::Failure(AdapterError(
                    ErrorCode::CallbackFailed, snapshot.error, id));
            }
            return Result<void>::Success();
        };
        descriptor.lifecycle.stop = [job]() { job->Stop(); };
        descriptor.lifecycle.shutdown = [job]() { job->Shutdown(); };
        return registry.Register(std::move(descriptor));
    }
}
