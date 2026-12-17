#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace GPlatform::Project
{
    struct MediaCacheQuota
    {
        std::uint64_t maximumBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
        std::size_t maximumEntries = 4096;
    };

    struct MediaCacheStatistics
    {
        std::uint64_t bytes = 0;
        std::size_t entries = 0;
        std::uint64_t hits = 0;
        std::uint64_t misses = 0;
        std::uint64_t evictions = 0;
    };

    // Content-keyed cache for completed immutable media artifacts.
    // Keys are relative, validated path components (normally SHA/pipeline/type).
    class MediaArtifactCache final
    {
    public:
        [[nodiscard]] bool Start(const std::filesystem::path& cacheRoot,
            MediaCacheQuota quota = {});
        [[nodiscard]] bool Lookup(const std::string& key, const std::string& artifactName,
            std::filesystem::path& result);
        [[nodiscard]] bool Register(const std::string& key, const std::string& artifactName);
        [[nodiscard]] bool EnforceQuota();
        [[nodiscard]] MediaCacheStatistics GetStatistics() const;
        void Shutdown() noexcept;

    private:
        [[nodiscard]] bool Resolve(const std::string& key, const std::string& artifactName,
            std::filesystem::path& result) const;
        mutable std::mutex m_mutex;
        std::filesystem::path m_root;
        MediaCacheQuota m_quota;
        MediaCacheStatistics m_statistics;
        bool m_started = false;
    };
}
