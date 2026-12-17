#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <stop_token>
#include <thread>
#include <vector>

namespace GPlatform::Project
{
    enum class ExportJobStatus : unsigned char { Idle, Queued, Validating, ResolvingDependencies, Cooking, Completed, Failed, Cancelled };

    struct ExportDependency
    {
        std::string assetId;
        std::filesystem::path relativePath;
        std::vector<std::string> dependencies;
        std::string sha256;
        std::uint64_t sizeBytes = 0;
    };

    struct ProjectExportSnapshot
    {
        std::string jobId;
        ExportJobStatus status = ExportJobStatus::Idle;
        double progress = 0.0;
        std::string message;
        std::string error;
        std::filesystem::path packagePath;
        std::filesystem::path manifestPath;
        std::filesystem::path reportPath;
        std::vector<ExportDependency> dependencies;
        std::chrono::system_clock::time_point startedAt{};
        std::chrono::system_clock::time_point finishedAt{};
    };

    struct ProjectExportOptions
    {
        bool verifyHashesAfterCook = true;
    };

    // Owns one cancellable export job. The worker is joined before destruction;
    // callers poll Snapshot() from the editor thread and never block the UI.
    class ProjectExportService final
    {
    public:
        ProjectExportService() = default;
        ~ProjectExportService();
        ProjectExportService(const ProjectExportService&) = delete;
        ProjectExportService& operator=(const ProjectExportService&) = delete;

        [[nodiscard]] bool StartExport(const std::filesystem::path& manifestPath,
            const std::filesystem::path& packagePath, ProjectExportOptions options = {});
        [[nodiscard]] ProjectExportSnapshot Snapshot() const;
        [[nodiscard]] static bool VerifyEmbeddedManifest(const std::filesystem::path& projectRoot,
            std::string* error = nullptr) noexcept;
        void Cancel() noexcept;
        void Wait() noexcept;

    private:
        void Run(std::filesystem::path manifestPath, std::filesystem::path packagePath,
            ProjectExportOptions options, std::stop_token stop) noexcept;
        mutable std::mutex m_mutex;
        ProjectExportSnapshot m_snapshot;
        std::jthread m_worker;
        std::atomic_bool m_cancelRequested{false};
    };
}
