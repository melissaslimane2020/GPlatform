#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/MediaArtifactCache.hpp"
#include "GPlatform/Project/IMediaProcessingBackend.hpp"

#include <atomic>
#include <cstddef>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace GPlatform::Project
{
    enum class MediaJobState : std::uint8_t { Queued, Running, Completed, Failed, Cancelled };
    enum class MediaJobPriority : std::uint8_t { Low = 0, Normal = 1, High = 2, Critical = 3 };

    struct MediaProcessingSnapshot
    {
        std::uint64_t jobId = 0;
        std::string assetId;
        MediaJobState state = MediaJobState::Queued;
        unsigned progressPercent = 0;
        AssetMetadata metadata;
        std::filesystem::path thumbnailPath;
        std::filesystem::path waveformPath;
        std::vector<float> waveformPeaks;
        std::vector<float> waveformRms;
        std::vector<std::string> warnings;
        MediaJobPriority priority = MediaJobPriority::Normal;
        std::uint32_t attemptCount = 0;
        std::string error;
    };

    // All consumers share the same stable asset identity and generated artifacts.
    // The Video Editor and Audio Mixer can retain this value without owning a second index.
    struct MediaAssetReference
    {
        std::string assetId;
        std::filesystem::path sourcePath;
        AssetMetadata metadata;
        std::filesystem::path thumbnailPath;
        std::filesystem::path waveformPath;
        std::vector<float> waveformPeaks;
        std::vector<float> waveformRms;
    };

    class MediaProcessingService final
    {
    public:
        // Admission limits bound retained job metadata, queued work, source size and
        // concurrent decoder work. These are service policy, not caller hints.
        static constexpr std::size_t MaxQueuedJobs = 256;
        static constexpr std::size_t MaxTrackedJobs = 1024;
        static constexpr std::size_t MaxWorkerCount = 2;
        static constexpr std::uintmax_t MaxSourceFileBytes = 512ULL * 1024ULL * 1024ULL;

        explicit MediaProcessingService(std::unique_ptr<IMediaProcessingBackend> backend = {});
        ~MediaProcessingService();

        MediaProcessingService(const MediaProcessingService&) = delete;
        MediaProcessingService& operator=(const MediaProcessingService&) = delete;

        [[nodiscard]] bool Start(const std::filesystem::path& projectRoot,
            const std::filesystem::path& assetDirectory, std::size_t workerCount = 0);
        [[nodiscard]] std::uint64_t Enqueue(const AssetRecord& asset, MediaJobPriority priority = MediaJobPriority::Normal);
        [[nodiscard]] bool Cancel(std::uint64_t jobId) noexcept;
        [[nodiscard]] bool GetSnapshot(std::uint64_t jobId, MediaProcessingSnapshot& result) const;
        [[nodiscard]] std::vector<MediaProcessingSnapshot> GetSnapshots() const;
        [[nodiscard]] bool GetAssetReference(std::uint64_t jobId, MediaAssetReference& result) const;
        [[nodiscard]] std::size_t PendingCount() const noexcept;
        [[nodiscard]] bool IsRunning() const noexcept;
        void Shutdown() noexcept;

    private:
        struct Job;
        void WorkerLoop() noexcept;
        void Process(const std::shared_ptr<Job>& job) noexcept;
        [[nodiscard]] bool LoadPendingJobsLocked();
        [[nodiscard]] bool PersistPendingJobsLocked() noexcept;

        mutable std::mutex m_mutex;
        std::mutex m_lifecycleMutex;
        std::condition_variable m_condition;
        std::deque<std::shared_ptr<Job>> m_queue;
        std::unordered_map<std::uint64_t, std::shared_ptr<Job>> m_jobs;
        std::vector<std::thread> m_workers;
        std::filesystem::path m_projectRoot;
        std::filesystem::path m_assetRoot;
        std::filesystem::path m_cacheRoot;
        std::filesystem::path m_persistencePath;
        std::uint64_t m_nextSequence = 1;
        MediaArtifactCache m_artifactCache;
        std::unique_ptr<IMediaProcessingBackend> m_backend;
        std::uint64_t m_nextJobId = 1;
        bool m_accepting = false;
        bool m_stopping = false;
    };
}
