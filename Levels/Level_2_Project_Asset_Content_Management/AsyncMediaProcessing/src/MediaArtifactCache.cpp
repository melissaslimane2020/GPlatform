#include "GPlatform/Project/MediaArtifactCache.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <vector>

namespace GPlatform::Project
{
    namespace
    {
        bool SafeComponent(const std::string& value)
        {
            return !value.empty() && value.size() <= 128 &&
                std::all_of(value.begin(), value.end(), [](unsigned char c)
                {
                    return std::isalnum(c) || c == '-' || c == '_';
                });
        }

        bool Within(const std::filesystem::path& child, const std::filesystem::path& root)
        {
            auto c = child.begin();
            auto r = root.begin();
            for (; r != root.end(); ++r, ++c)
                if (c == child.end() || *c != *r) return false;
            return true;
        }
    }

    bool MediaArtifactCache::Start(const std::filesystem::path& cacheRoot, MediaCacheQuota quota)
    {
        std::scoped_lock lock(m_mutex);
        if (m_started || quota.maximumBytes == 0 || quota.maximumEntries == 0) return false;
        std::error_code error;
        std::filesystem::create_directories(cacheRoot, error);
        if (error) return false;
        m_root = std::filesystem::canonical(cacheRoot, error);
        if (error || !std::filesystem::is_directory(m_root, error) || error) return false;
        m_quota = quota;
        m_statistics = {};
        m_started = true;
        return true;
    }

    bool MediaArtifactCache::Resolve(const std::string& key, const std::string& artifactName,
        std::filesystem::path& result) const
    {
        if (!SafeComponent(key) || !SafeComponent(artifactName)) return false;
        std::error_code error;
        const auto keyPath = m_root / key;
        const auto artifactPath = keyPath / artifactName;
        const auto keyStatus = std::filesystem::symlink_status(keyPath, error);
        if (error || std::filesystem::is_symlink(keyStatus) ||
            !std::filesystem::is_directory(keyStatus)) return false;
        const auto artifactStatus = std::filesystem::symlink_status(artifactPath, error);
        if (error || std::filesystem::is_symlink(artifactStatus) ||
            !std::filesystem::is_regular_file(artifactStatus)) return false;
        const auto candidate = std::filesystem::canonical(artifactPath, error);
        if (error || !Within(candidate, m_root)) return false;
        result = candidate;
        return true;
    }

    bool MediaArtifactCache::Lookup(const std::string& key, const std::string& artifactName,
        std::filesystem::path& result)
    {
        std::scoped_lock lock(m_mutex);
        if (!m_started) return false;
        if (!Resolve(key, artifactName, result))
        {
            ++m_statistics.misses;
            return false;
        }
        std::error_code error;
        const auto now = std::filesystem::file_time_type::clock::now();
        std::filesystem::last_write_time(result, now, error);
        if (error)
        {
            result.clear();
            ++m_statistics.misses;
            return false;
        }
        ++m_statistics.hits;
        return true;
    }

    bool MediaArtifactCache::Register(const std::string& key, const std::string& artifactName)
    {
        std::scoped_lock lock(m_mutex);
        if (!m_started) return false;
        std::filesystem::path artifact;
        if (!Resolve(key, artifactName, artifact)) return false;
        std::error_code error;
        std::filesystem::last_write_time(artifact, std::filesystem::file_time_type::clock::now(), error);
        if (error) return false;
        return true;
    }

    bool MediaArtifactCache::EnforceQuota()
    {
        std::scoped_lock lock(m_mutex);
        if (!m_started) return false;
        struct Entry { std::filesystem::path path; std::filesystem::file_time_type age; std::uint64_t size; };
        std::vector<Entry> entries;
        std::uint64_t total = 0;
        std::error_code error;
        for (std::filesystem::recursive_directory_iterator it(m_root,
            std::filesystem::directory_options::skip_permission_denied, error), end;
            it != end; it.increment(error))
        {
            if (error) { error.clear(); continue; }
            const auto status = it->symlink_status(error);
            if (error) { error.clear(); continue; }
            if (std::filesystem::is_symlink(status))
            {
                if (std::filesystem::is_directory(status)) it.disable_recursion_pending();
                continue;
            }
            if (!std::filesystem::is_regular_file(status)) continue;
            const auto size = it->file_size(error);
            if (error) { error.clear(); continue; }
            const auto age = it->last_write_time(error);
            if (error) { error.clear(); continue; }
            total += size;
            entries.push_back({it->path(), age, size});
        }
        std::sort(entries.begin(), entries.end(),
            [](const Entry& a, const Entry& b) { return a.age < b.age; });
        std::size_t removed = 0;
        for (const auto& entry : entries)
        {
            if (total <= m_quota.maximumBytes &&
                entries.size() - removed <= m_quota.maximumEntries) break;
            std::filesystem::remove(entry.path, error);
            if (!error)
            {
                total -= entry.size;
                ++removed;
                ++m_statistics.evictions;
            }
            error.clear();
        }
        m_statistics.bytes = total;
        m_statistics.entries = entries.size() - removed;
        return total <= m_quota.maximumBytes &&
            m_statistics.entries <= m_quota.maximumEntries;
    }

    MediaCacheStatistics MediaArtifactCache::GetStatistics() const
    {
        std::scoped_lock lock(m_mutex);
        auto result = m_statistics;
        return result;
    }

    void MediaArtifactCache::Shutdown() noexcept
    {
        std::scoped_lock lock(m_mutex);
        m_started = false;
        m_root.clear();
    }
}
