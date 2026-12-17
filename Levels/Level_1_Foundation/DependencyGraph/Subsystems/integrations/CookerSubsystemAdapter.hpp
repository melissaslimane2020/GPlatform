#pragma once

#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Subsystems/Subsystems.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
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
        std::uint64_t completedBytes = 0;
        std::uint64_t totalBytes = 0;
        std::string error;
    };

    // Owns one cancellable asynchronous package-cooking operation.
    class CookerJob final
    {
    public:
        explicit CookerJob(CookerJobOptions options) : options_(std::move(options)) {}
        ~CookerJob();

        CookerJob(const CookerJob&) = delete;
        CookerJob& operator=(const CookerJob&) = delete;

        [[nodiscard]] bool Initialize();
        [[nodiscard]] bool Start();
        void Stop() noexcept;
        void Shutdown() noexcept;
        [[nodiscard]] CookerJobSnapshot Snapshot() const;
        [[nodiscard]] const SubsystemId& Id() const noexcept { return options_.id; }

    private:
        void Execute(std::stop_token stopToken) noexcept;

        CookerJobOptions options_;
        mutable std::mutex mutex_;
        std::jthread worker_;
        std::atomic_bool cancelRequested_{false};
        CookerJobState state_ = CookerJobState::Created;
        std::uint64_t completedBytes_ = 0;
        std::uint64_t totalBytes_ = 0;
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
