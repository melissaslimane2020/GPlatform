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
    }

    CookerJob::~CookerJob()
    {
        Shutdown();
    }

    bool CookerJob::Initialize()
    {
        std::lock_guard lock(mutex_);
        if (state_ != CookerJobState::Created)
        {
            error_ = "Cooker job can only be initialized once.";
            return false;
        }
        if (options_.manifestPath.empty() || options_.packagePath.empty() ||
            options_.manifestPath == options_.packagePath)
        {
            error_ = "Cooker job requires distinct manifest and package paths.";
            state_ = CookerJobState::Failed;
            return false;
        }

        std::error_code filesystemError;
        if (!std::filesystem::is_regular_file(options_.manifestPath, filesystemError) || filesystemError)
        {
            error_ = filesystemError ? filesystemError.message() : "Project manifest does not exist.";
            state_ = CookerJobState::Failed;
            return false;
        }

        const auto parent = options_.packagePath.parent_path();
        if (!parent.empty())
        {
            std::filesystem::create_directories(parent, filesystemError);
            if (filesystemError)
            {
                error_ = "Could not create package output directory: " + filesystemError.message();
                state_ = CookerJobState::Failed;
                return false;
            }
        }

        state_ = CookerJobState::Ready;
        error_.clear();
        completedBytes_ = totalBytes_ = 0;
        cancelRequested_.store(false, std::memory_order_release);
        return true;
    }

    bool CookerJob::Start()
    {
        std::lock_guard lock(mutex_);
        if (state_ != CookerJobState::Ready)
        {
            error_ = "Cooker job must be initialized and ready before Start.";
            return false;
        }

        completedBytes_ = totalBytes_ = 0;
        error_.clear();
        cancelRequested_.store(false, std::memory_order_release);
        state_ = CookerJobState::Running;
        try
        {
            worker_ = std::jthread([this](std::stop_token stopToken) { Execute(stopToken); });
        }
        catch (const std::exception& exception)
        {
            state_ = CookerJobState::Failed;
            error_ = exception.what();
            return false;
        }
        catch (...)
        {
            state_ = CookerJobState::Failed;
            error_ = "Could not create the cooker worker thread.";
            return false;
        }
        return true;
    }

    void CookerJob::Execute(std::stop_token stopToken) noexcept
    {
        Project::AssetCookOptions options;
        options.onProgress = [this, stopToken](std::uint64_t completed, std::uint64_t total)
        {
            {
                std::lock_guard lock(mutex_);
                completedBytes_ = completed;
                totalBytes_ = total;
            }
            return !stopToken.stop_requested() &&
                !cancelRequested_.load(std::memory_order_acquire);
        };

        std::string cookError;
        const bool succeeded = Project::AssetCooker::CookProject(
            options_.manifestPath, options_.packagePath, options, &cookError);

        std::lock_guard lock(mutex_);
        completedBytes_ = succeeded ? totalBytes_ : completedBytes_;
        if (succeeded)
        {
            state_ = CookerJobState::Succeeded;
            error_.clear();
        }
        else if (stopToken.stop_requested() || cancelRequested_.load(std::memory_order_acquire))
        {
            state_ = CookerJobState::Cancelled;
            error_ = cookError.empty() ? "Package cooking was cancelled." : std::move(cookError);
        }
        else
        {
            state_ = CookerJobState::Failed;
            error_ = cookError.empty() ? "Package cooking failed without an error message." : std::move(cookError);
        }
    }

    void CookerJob::Stop() noexcept
    {
        cancelRequested_.store(true, std::memory_order_release);
        std::jthread worker;
        {
            std::lock_guard lock(mutex_);
            if (worker_.joinable())
            {
                worker_.request_stop();
                worker = std::move(worker_);
            }
        }
        if (worker.joinable()) worker.join();

        std::lock_guard lock(mutex_);
        if (state_ == CookerJobState::Running)
        {
            state_ = CookerJobState::Cancelled;
            error_ = "Package cooking was cancelled.";
        }
    }

    void CookerJob::Shutdown() noexcept
    {
        Stop();
        std::lock_guard lock(mutex_);
        state_ = CookerJobState::Shutdown;
    }

    CookerJobSnapshot CookerJob::Snapshot() const
    {
        std::lock_guard lock(mutex_);
        return CookerJobSnapshot{state_, completedBytes_, totalBytes_, error_};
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
        descriptor.description = "Owns and runs a cancellable asynchronous .gpack cooking operation.";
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
