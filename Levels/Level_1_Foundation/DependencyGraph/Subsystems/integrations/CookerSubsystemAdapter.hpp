#pragma once

#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace GPlatform::Subsystems::Integrations
{
    enum class CookerJobState
    {
        Created,
        Ready,
        Running,
        Succeeded,
        Failed,
        Cancelled,
        Shutdown
    };

    struct CookerJobOptions
    {
        std::filesystem::path manifestPath;
        std::filesystem::path packagePath;
        SubsystemId id{"project.cooker"};
    };

    struct CookerJobSnapshot
    {
        CookerJobState state = CookerJobState::Created;
        double progress = 0.0;
        std::string message;
        std::string error;
    };

    // Owns the complete dependency-aware ProjectExportService operation.
    // Export runs asynchronously; Stop requests cancellation and joins its worker.
    class CookerJob final
    {
    public:
        explicit CookerJob(CookerJobOptions options) : options_(std::move(options)) {}
        ~CookerJob() = default;

        CookerJob(const CookerJob&) = delete;
        CookerJob& operator=(const CookerJob&) = delete;

        [[nodiscard]] bool Initialize();
        [[nodiscard]] bool Start();
        void Stop() noexcept;
        void Shutdown() noexcept;
        [[nodiscard]] CookerJobSnapshot Snapshot() const;
        [[nodiscard]] const SubsystemId& Id() const noexcept { return options_.id; }

    private:
        CookerJobOptions options_;
        mutable std::mutex mutex_;
        Project::ProjectExportService exportService_;
        bool initialized_ = false;
        bool started_ = false;
        bool shutdown_ = false;
        std::string error_;
    };

    class CookerSubsystemAdapter final
    {
    public:
        [[nodiscard]] static Result<void> Register(
            SubsystemRegistry& registry,
            std::shared_ptr<CookerJob> job);
    };
}
