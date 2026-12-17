#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <cstdint>
#include <vector>

namespace GPlatform::Project
{
    // Platform boundary for media processing. The service depends only on this
    // contract; Windows APIs and codec details stay in the platform backend.
    // Calls may arrive concurrently from multiple workers and from journal persistence;
    // implementations must be thread-safe or provide their own serialization.
    class IMediaProcessingBackend
    {
    public:
        virtual ~IMediaProcessingBackend() = default;

        [[nodiscard]] virtual bool ComputeSha256(const std::filesystem::path& source,
            const std::atomic_bool& cancelled, std::string& digest,
            const std::function<void(unsigned)>& progress) = 0;
        [[nodiscard]] virtual bool WriteImageThumbnail(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled) = 0;
        [[nodiscard]] virtual bool BuildAudioWaveform(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled,
            std::uint64_t duration100ns, std::vector<float>& peaks, std::vector<float>& rms) = 0;
        [[nodiscard]] virtual bool WriteVideoThumbnail(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled) = 0;
        [[nodiscard]] virtual bool PublishAtomically(const std::filesystem::path& temporary,
            const std::filesystem::path& destination) = 0;
    };

    // Returns the native backend for this build. A different implementation can
    // be injected into MediaProcessingService without changing the job pipeline.
    [[nodiscard]] std::unique_ptr<IMediaProcessingBackend> CreateDefaultMediaProcessingBackend();
}
