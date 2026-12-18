#include "GPlatform/Project/MediaProcessingService.hpp"
#include "GPlatform/Project/IMediaProcessingBackend.hpp"
#include "GPlatform/Project/MediaMetadataExtractor.hpp"


#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <stdexcept>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>
#include <unordered_set>

namespace GPlatform::Project
{
    namespace
    {
        bool IsWithin(const std::filesystem::path& candidate, const std::filesystem::path& parent)
        {
            std::error_code error;
            const auto child = std::filesystem::weakly_canonical(candidate, error);
            if (error) return false;
            const auto base = std::filesystem::weakly_canonical(parent, error);
            if (error) return false;
            auto c = child.begin();
            auto p = base.begin();
            for (; p != base.end(); ++p, ++c)
            {
                if (c == child.end()) return false;
#ifdef _WIN32
                auto left = c->wstring(), right = p->wstring();
                std::transform(left.begin(), left.end(), left.begin(),
                    [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
                std::transform(right.begin(), right.end(), right.begin(),
                    [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
                if (left != right) return false;
#else
                if (*c != *p) return false;
#endif
            }
            return true;
        }

        bool IsSafeAssetId(const std::string& value)
        {
            return !value.empty() && value.size() <= 128 &&
                std::all_of(value.begin(), value.end(), [](unsigned char ch)
                {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
                });
        }

        template<class T> bool ReadValue(std::ifstream& file, T& value)
        {
            file.read(reinterpret_cast<char*>(&value), sizeof(T));
            return static_cast<bool>(file);
        }

        bool BuildWaveform(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled,
            std::vector<float>& peaks, std::vector<float>& rms)
        {
            std::ifstream input(source, std::ios::binary);
            if (!input) return false;
            char riff[4]{}, wave[4]{};
            std::uint32_t riffSize = 0;
            input.read(riff, 4);
            if (!ReadValue(input, riffSize)) return false;
            input.read(wave, 4);
            if (!input || std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(wave, "WAVE", 4) != 0)
                return false;

            std::uint16_t format = 0, channels = 0, bits = 0, blockAlign = 0;
            std::uint32_t sampleRate = 0, dataBytes = 0;
            std::streampos dataOffset{};
            while (input && !input.eof())
            {
                char chunkId[4]{};
                std::uint32_t chunkSize = 0;
                input.read(chunkId, 4);
                if (!input || !ReadValue(input, chunkSize)) break;
                const auto chunkStart = input.tellg();
                if (std::memcmp(chunkId, "fmt ", 4) == 0)
                {
                    if (chunkSize < 16) return false;
                    std::uint16_t extra = 0;
                    if (!ReadValue(input, format) || !ReadValue(input, channels) ||
                        !ReadValue(input, sampleRate) || !ReadValue(input, riffSize) ||
                        !ReadValue(input, blockAlign) || !ReadValue(input, bits)) return false;
                    if (chunkSize >= 18 && !ReadValue(input, extra)) return false;
                }
                else if (std::memcmp(chunkId, "data", 4) == 0)
                {
                    dataOffset = chunkStart;
                    dataBytes = chunkSize;
                }
                input.seekg(chunkStart + static_cast<std::streamoff>(chunkSize + (chunkSize & 1U)));
                if (dataOffset != std::streampos{} && format != 0) break;
            }
            if (dataOffset == std::streampos{} || channels == 0 || channels > 32 ||
                blockAlign == 0 || sampleRate == 0 || dataBytes < blockAlign ||
                !((format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) ||
                  (format == 3 && bits == 32))) return false;

            const std::uint64_t frames = dataBytes / blockAlign;
            constexpr std::size_t bucketCount = 512;
            peaks.assign(bucketCount, 0.0f);
            rms.assign(bucketCount, 0.0f);
            std::vector<double> squareSums(bucketCount, 0.0);
            std::vector<std::uint64_t> sampleCounts(bucketCount, 0);
            input.clear();
            input.seekg(dataOffset);
            const std::uint64_t bytesPerSample = bits / 8;
            for (std::uint64_t frame = 0; frame < frames; ++frame)
            {
                if ((frame & 4095U) == 0 && cancelled.load(std::memory_order_relaxed))
                { peaks.clear(); return false; }
                float peak = 0.0f;
                for (std::uint16_t channel = 0; channel < channels; ++channel)
                {
                    std::array<unsigned char, 4> sample{};
                    input.read(reinterpret_cast<char*>(sample.data()), static_cast<std::streamsize>(bytesPerSample));
                    if (!input) { peaks.clear(); return false; }
                    float value = 0.0f;
                    if (format == 3)
                        std::memcpy(&value, sample.data(), sizeof(float));
                    else if (bits == 8)
                        value = (static_cast<int>(sample[0]) - 128) / 128.0f;
                    else if (bits == 16)
                    {
                        const auto raw = static_cast<std::int16_t>(sample[0] | (sample[1] << 8));
                        value = static_cast<float>(raw) / 32768.0f;
                    }
                    else if (bits == 24)
                    {
                        std::int32_t raw = static_cast<std::int32_t>(sample[0]) |
                            (static_cast<std::int32_t>(sample[1]) << 8) |
                            (static_cast<std::int32_t>(sample[2]) << 16);
                        if (raw & 0x800000) raw |= static_cast<std::int32_t>(0xff000000);
                        value = static_cast<float>(raw) / 8388608.0f;
                    }
                    else
                    {
                        const auto raw = static_cast<std::int32_t>(
                            static_cast<std::uint32_t>(sample[0]) |
                            (static_cast<std::uint32_t>(sample[1]) << 8) |
                            (static_cast<std::uint32_t>(sample[2]) << 16) |
                            (static_cast<std::uint32_t>(sample[3]) << 24));
                        value = static_cast<float>(static_cast<double>(raw) / 2147483648.0);
                    }
                    if (std::isfinite(value))
                    {
                        peak = (std::max)(peak, std::abs(value));
                        const auto sampleBucket = static_cast<std::size_t>(
                            (static_cast<long double>(frame) * bucketCount) / frames);
                        squareSums[sampleBucket] += static_cast<double>(value) * value;
                        ++sampleCounts[sampleBucket];
                    }
                }
                const auto consumedSampleBytes = static_cast<std::uint64_t>(channels) * bytesPerSample;
                if (blockAlign > consumedSampleBytes)
                    input.seekg(static_cast<std::streamoff>(blockAlign - consumedSampleBytes), std::ios::cur);
                if (!input) { peaks.clear(); return false; }
                const auto bucket = static_cast<std::size_t>(
                    (static_cast<long double>(frame) * bucketCount) / frames);
                peaks[(std::min)(bucket, bucketCount - 1)] =
                    (std::max)(peaks[(std::min)(bucket, bucketCount - 1)], peak);
            }

            for (std::size_t i = 0; i < bucketCount; ++i)
                rms[i] = sampleCounts[i] ? static_cast<float>(std::sqrt(squareSums[i] / sampleCounts[i])) : 0.0f;
            std::ofstream output(destination, std::ios::binary | std::ios::trunc);
            if (!output) { peaks.clear(); rms.clear(); return false; }
            constexpr char magic[] = "GPLATFORM_WAVEFORM_2";
            output.write(magic, sizeof(magic));
            const auto count = static_cast<std::uint32_t>(peaks.size());
            output.write(reinterpret_cast<const char*>(&sampleRate), sizeof(sampleRate));
            output.write(reinterpret_cast<const char*>(&channels), sizeof(channels));
            const auto duration100ns = static_cast<std::uint64_t>(
                (static_cast<long double>(frames) * 10000000.0L) / sampleRate);
            output.write(reinterpret_cast<const char*>(&duration100ns), sizeof(duration100ns));
            output.write(reinterpret_cast<const char*>(&count), sizeof(count));
            output.write(reinterpret_cast<const char*>(peaks.data()), static_cast<std::streamsize>(peaks.size() * sizeof(float)));
            output.write(reinterpret_cast<const char*>(rms.data()), static_cast<std::streamsize>(rms.size() * sizeof(float)));
            if (!output) { peaks.clear(); rms.clear(); return false; }
            return true;
        }

        bool ReadWaveform(const std::filesystem::path& path,
            std::vector<float>& peaks, std::vector<float>& rms)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input) return false;
            constexpr char expected[] = "GPLATFORM_WAVEFORM_2";
            char magic[sizeof(expected)]{};
            input.read(magic, sizeof(magic));
            std::uint32_t sampleRate = 0, count = 0;
            std::uint16_t channels = 0;
            std::uint64_t duration = 0;
            if (!input || std::memcmp(magic, expected, sizeof(expected)) != 0 ||
                !ReadValue(input, sampleRate) || !ReadValue(input, channels) ||
                !ReadValue(input, duration) || !ReadValue(input, count) ||
                sampleRate == 0 || channels == 0 || channels > 32 || duration == 0 ||
                count != 512) return false;
            std::vector<float> loadedPeaks(count), loadedRms(count);
            input.read(reinterpret_cast<char*>(loadedPeaks.data()),
                static_cast<std::streamsize>(loadedPeaks.size() * sizeof(float)));
            input.read(reinterpret_cast<char*>(loadedRms.data()),
                static_cast<std::streamsize>(loadedRms.size() * sizeof(float)));
            if (!input || input.peek() != std::char_traits<char>::eof()) return false;
            for (const float value : loadedPeaks)
                if (!std::isfinite(value) || value < 0.0f || value > 1.0f) return false;
            for (const float value : loadedRms)
                if (!std::isfinite(value) || value < 0.0f || value > 1.0f) return false;
            peaks = std::move(loadedPeaks);
            rms = std::move(loadedRms);
            return true;
        }

    }

    struct MediaProcessingService::Job
    {
        MediaProcessingSnapshot result;
        std::filesystem::path sourcePath;
        std::atomic_bool cancelled{false};
        MediaJobPriority priority = MediaJobPriority::Normal;
        std::uint32_t attemptCount = 0;
        std::uint64_t sequence = 0;
        std::chrono::steady_clock::time_point nextAttemptAt{};
        bool retryableFailure = false;
    };

    MediaProcessingService::MediaProcessingService(std::unique_ptr<IMediaProcessingBackend> backend)
        : m_backend(backend ? std::move(backend) : CreateDefaultMediaProcessingBackend())
    {
    }

    MediaProcessingService::~MediaProcessingService()
    {
        Shutdown();
    }

    bool MediaProcessingService::Start(const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetDirectory, std::size_t workerCount)
    {
        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        std::unique_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty() || !m_backend) return false;
        std::error_code error;
        const auto previousProjectRoot = m_projectRoot;
        m_projectRoot = std::filesystem::weakly_canonical(projectRoot, error);
        if (error || m_projectRoot.empty()) return false;
        if (!m_jobs.empty() &&
            (!IsWithin(previousProjectRoot, m_projectRoot) || !IsWithin(m_projectRoot, previousProjectRoot)))
            return false;
        const auto previousAssetRoot = m_assetRoot;
        m_assetRoot = std::filesystem::weakly_canonical(m_projectRoot / assetDirectory, error);
        if (error || !IsWithin(m_assetRoot, m_projectRoot)) return false;
        if (!m_jobs.empty() &&
            (!IsWithin(previousAssetRoot, m_assetRoot) || !IsWithin(m_assetRoot, previousAssetRoot)))
            return false;
        m_cacheRoot = m_projectRoot / L".gplatform-media-cache";
        m_persistencePath = m_projectRoot / L".gplatform-media-jobs.bin";
        if (!m_artifactCache.Start(m_cacheRoot)) return false;
        if (m_jobs.empty() && !LoadPendingJobsLocked())
        {
            m_jobs.clear();
            m_queue.clear();
            m_nextJobId = 1;
            m_nextSequence = 1;
            m_artifactCache.Shutdown();
            return false;
        }

        const auto hardware = static_cast<std::size_t>(std::thread::hardware_concurrency());
        const auto requested = workerCount == 0 ? (hardware > 1 ? hardware - 1 : 1) : workerCount;
        const auto count = std::clamp(requested, std::size_t{1}, MaxWorkerCount);
        m_stopping = false;
        m_accepting = true;
        try
        {
            m_workers.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
                m_workers.emplace_back([this] { WorkerLoop(); });
        }
        catch (...)
        {
            m_accepting = false;
            m_stopping = true;
            m_condition.notify_all();
            lock.unlock();
            for (auto& worker : m_workers) if (worker.joinable()) worker.join();
            lock.lock();
            m_workers.clear();
            m_stopping = false;
            m_artifactCache.Shutdown();
            return false;
        }
        return true;
    }

    std::uint64_t MediaProcessingService::Enqueue(const AssetRecord& asset, MediaJobPriority priority)
    {
        std::scoped_lock lock(m_mutex);
        if (!m_accepting || m_stopping || !IsSafeAssetId(asset.id) ||
            static_cast<unsigned>(priority) > static_cast<unsigned>(MediaJobPriority::Critical) ||
            m_jobs.size() >= MaxTrackedJobs || m_queue.size() >= MaxQueuedJobs) return 0;
        std::error_code error;
        const auto source = std::filesystem::weakly_canonical(m_projectRoot / asset.relativePath, error);
        if (error || !IsWithin(source, m_assetRoot) ||
            !std::filesystem::is_regular_file(source, error) || error) return 0;
        const auto sourceBytes = std::filesystem::file_size(source, error);
        if (error || sourceBytes > MaxSourceFileBytes) return 0;

        if (m_nextJobId == 0 || m_nextJobId == (std::numeric_limits<std::uint64_t>::max)() ||
            m_nextSequence == 0 || m_nextSequence == (std::numeric_limits<std::uint64_t>::max)()) return 0;

        for (const auto& [existingId, existing] : m_jobs)
            if (existing->result.assetId == asset.id &&
                (existing->result.state == MediaJobState::Queued ||
                 existing->result.state == MediaJobState::Running))
                return existingId;

        auto job = std::make_shared<Job>();
        job->sourcePath = source;
        job->result.jobId = m_nextJobId++;
        if (job->result.jobId == 0) job->result.jobId = m_nextJobId++;
        job->result.assetId = asset.id;
        job->result.state = MediaJobState::Queued;
        job->priority = priority;
        job->result.priority = priority;
        job->sequence = m_nextSequence++;
        job->nextAttemptAt = std::chrono::steady_clock::now();
        m_jobs.emplace(job->result.jobId, job);
        m_queue.push_back(job);
        if (!PersistPendingJobsLocked())
        {
            m_queue.pop_back();
            m_jobs.erase(job->result.jobId);
            return 0;
        }
        m_condition.notify_one();
        return job->result.jobId;
    }

    bool MediaProcessingService::Cancel(const std::uint64_t jobId) noexcept
    {
        std::scoped_lock lock(m_mutex);
        const auto found = m_jobs.find(jobId);
        if (found == m_jobs.end()) return false;
        auto& job = *found->second;
        if (job.result.state == MediaJobState::Completed ||
            job.result.state == MediaJobState::Failed ||
            job.result.state == MediaJobState::Cancelled) return false;
        job.cancelled.store(true, std::memory_order_release);
        if (job.result.state == MediaJobState::Queued)
        {
            m_queue.erase(std::remove(m_queue.begin(), m_queue.end(), found->second), m_queue.end());
            job.result.state = MediaJobState::Cancelled;
            job.result.error = "Cancelled before processing started.";
        }
        (void)PersistPendingJobsLocked();
        m_condition.notify_all();
        return true;
    }

    bool MediaProcessingService::GetSnapshot(const std::uint64_t jobId,
        MediaProcessingSnapshot& result) const
    {
        std::scoped_lock lock(m_mutex);
        const auto found = m_jobs.find(jobId);
        if (found == m_jobs.end()) return false;
        result = found->second->result;
        return true;
    }

    std::vector<MediaProcessingSnapshot> MediaProcessingService::GetSnapshots() const
    {
        std::vector<MediaProcessingSnapshot> results;
        std::scoped_lock lock(m_mutex);
        results.reserve(m_jobs.size());
        for (const auto& [id, job] : m_jobs) { (void)id; results.push_back(job->result); }
        std::sort(results.begin(), results.end(),
            [](const auto& left, const auto& right) { return left.jobId < right.jobId; });
        return results;
    }

    bool MediaProcessingService::GetAssetReference(const std::uint64_t jobId,
        MediaAssetReference& result) const
    {
        std::scoped_lock lock(m_mutex);
        const auto found = m_jobs.find(jobId);
        if (found == m_jobs.end() || found->second->result.state != MediaJobState::Completed)
            return false;
        const auto& job = *found->second;
        result.assetId = job.result.assetId;
        result.sourcePath = job.sourcePath;
        result.metadata = job.result.metadata;
        result.thumbnailPath = job.result.thumbnailPath;
        result.waveformPath = job.result.waveformPath;
        result.waveformPeaks = job.result.waveformPeaks;
        result.waveformRms = job.result.waveformRms;
        return true;
    }

    std::size_t MediaProcessingService::PendingCount() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_queue.size();
    }

    bool MediaProcessingService::IsRunning() const noexcept
    {
        std::scoped_lock lock(m_mutex);
        return m_accepting;
    }

    void MediaProcessingService::Shutdown() noexcept
    {
        std::scoped_lock lifecycleLock(m_lifecycleMutex);
        {
            std::scoped_lock lock(m_mutex);
            if (m_workers.empty()) { m_accepting = false; m_stopping = false; return; }
            m_accepting = false;
            m_stopping = true;
            // Shutdown is a pause, not a user cancellation: preserve queued jobs for restart.
            // In-flight work is allowed to finish; the worker loop stops before taking another job.
            (void)PersistPendingJobsLocked();
        }
        m_condition.notify_all();
        for (auto& worker : m_workers) if (worker.joinable()) worker.join();
        std::scoped_lock lock(m_mutex);
        (void)PersistPendingJobsLocked();
        m_workers.clear();
        m_stopping = false;
        m_artifactCache.Shutdown();
    }

    bool MediaProcessingService::PersistPendingJobsLocked() noexcept
    {
        std::filesystem::path temporary;
        try
        {
        if (m_persistencePath.empty() || !m_backend) return false;
        temporary = m_persistencePath;
        temporary += ".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        constexpr char magic[8] = { 'G','P','M','J','O','B','0','2' };
        output.write(magic, sizeof(magic));
        output.write(reinterpret_cast<const char*>(&m_nextJobId), sizeof(m_nextJobId));
        std::uint32_t count = 0;
        for (const auto& [id, job] : m_jobs)
        {
            (void)id;
            if ((job->result.state == MediaJobState::Queued || job->result.state == MediaJobState::Running) &&
                !job->cancelled.load(std::memory_order_relaxed))
                ++count;
        }
        output.write(reinterpret_cast<const char*>(&count), sizeof(count));
        for (const auto& [id, job] : m_jobs)
        {
            (void)id;
            if ((job->result.state != MediaJobState::Queued && job->result.state != MediaJobState::Running) ||
                job->cancelled.load(std::memory_order_relaxed))
                continue;
            const auto relative = job->sourcePath.lexically_relative(m_projectRoot).generic_string();
            if (relative.empty() || relative.size() > 4096 || job->result.assetId.size() > 128)
            { output.close(); std::error_code ignored; std::filesystem::remove(temporary, ignored); return false; }
            const auto jobId = job->result.jobId;
            const auto idLength = static_cast<std::uint16_t>(job->result.assetId.size());
            const auto pathLength = static_cast<std::uint16_t>(relative.size());
            const auto priority = static_cast<std::uint8_t>(job->priority);
            const auto attempts = job->attemptCount;
            const auto sequence = job->sequence;
            const auto remaining = job->nextAttemptAt > std::chrono::steady_clock::now()
                ? std::chrono::duration_cast<std::chrono::milliseconds>(
                    job->nextAttemptAt - std::chrono::steady_clock::now()).count() : 0;
            const auto delayMs = static_cast<std::uint32_t>((std::min<std::int64_t>)(remaining, 4000));
            output.write(reinterpret_cast<const char*>(&jobId), sizeof(jobId));
            output.write(reinterpret_cast<const char*>(&idLength), sizeof(idLength));
            output.write(reinterpret_cast<const char*>(&pathLength), sizeof(pathLength));
            output.write(reinterpret_cast<const char*>(&priority), sizeof(priority));
            output.write(reinterpret_cast<const char*>(&attempts), sizeof(attempts));
            output.write(reinterpret_cast<const char*>(&sequence), sizeof(sequence));
            output.write(reinterpret_cast<const char*>(&delayMs), sizeof(delayMs));
            output.write(job->result.assetId.data(), idLength);
            output.write(relative.data(), pathLength);
            if (!output) break;
        }
        output.flush();
        const bool written = static_cast<bool>(output);
        output.close();
        if (!written || !m_backend->PublishAtomically(temporary, m_persistencePath))
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        return true;
        }
        catch (...)
        {
            std::error_code ignored;
            if (!temporary.empty()) std::filesystem::remove(temporary, ignored);
            return false;
        }
    }

    bool MediaProcessingService::LoadPendingJobsLocked()
    {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(m_persistencePath, error);
        if (error == std::errc::no_such_file_or_directory ||
            (!error && status.type() == std::filesystem::file_type::not_found)) return true;
        if (error || std::filesystem::is_symlink(status) ||
            !std::filesystem::is_regular_file(status)) return false;
        const auto fileSize = std::filesystem::file_size(m_persistencePath, error);
        if (error || fileSize > 8U * 1024U * 1024U) return false;
        std::ifstream input(m_persistencePath, std::ios::binary);
        if (!input) return false;
        char magic[8]{};
        std::uint64_t nextId = 1;
        std::uint32_t count = 0;
        input.read(magic, sizeof(magic));
        input.read(reinterpret_cast<char*>(&nextId), sizeof(nextId));
        input.read(reinterpret_cast<char*>(&count), sizeof(count));
        constexpr char expected[8] = { 'G','P','M','J','O','B','0','2' };
        if (!input || std::memcmp(magic, expected, sizeof(expected)) != 0 ||
            nextId == 0 || count > MaxQueuedJobs + MaxWorkerCount) return false;
        std::uint64_t maximumId = 0;
        std::unordered_set<std::uint64_t> seenJobIds;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            std::uint64_t jobId = 0;
            std::uint16_t idLength = 0, pathLength = 0;
            std::uint8_t priority = 0;
            std::uint32_t attempts = 0, delayMs = 0;
            std::uint64_t sequence = 0;
            input.read(reinterpret_cast<char*>(&jobId), sizeof(jobId));
            input.read(reinterpret_cast<char*>(&idLength), sizeof(idLength));
            input.read(reinterpret_cast<char*>(&pathLength), sizeof(pathLength));
            input.read(reinterpret_cast<char*>(&priority), sizeof(priority));
            input.read(reinterpret_cast<char*>(&attempts), sizeof(attempts));
            input.read(reinterpret_cast<char*>(&sequence), sizeof(sequence));
            input.read(reinterpret_cast<char*>(&delayMs), sizeof(delayMs));
            if (!input || jobId == 0 || !seenJobIds.insert(jobId).second ||
                idLength == 0 || idLength > 128 || pathLength == 0 ||
                pathLength > 4096 || priority > static_cast<std::uint8_t>(MediaJobPriority::Critical) ||
                attempts > 3 || sequence == 0 ||
                sequence == (std::numeric_limits<std::uint64_t>::max)() || delayMs > 4000) return false;
            std::string assetId(idLength, '\0'), relativeText(pathLength, '\0');
            input.read(assetId.data(), idLength);
            input.read(relativeText.data(), pathLength);
            if (!input || !IsSafeAssetId(assetId) ||
                relativeText.find('\0') != std::string::npos) return false;
            const std::filesystem::path relative = std::filesystem::u8path(relativeText);
            if (relative.empty() || relative.is_absolute() || relative.has_root_name()) return false;
            for (const auto& component : relative)
                if (component == L".." || component == L".") return false;
            const auto source = std::filesystem::weakly_canonical(m_projectRoot / relative, error);
            if (error || !IsWithin(source, m_assetRoot) ||
                !std::filesystem::is_regular_file(source, error) || error) { error.clear(); continue; }
            auto job = std::make_shared<Job>();
            job->sourcePath = source;
            job->priority = static_cast<MediaJobPriority>(priority);
            job->attemptCount = attempts;
            job->sequence = sequence;
            job->nextAttemptAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(delayMs);
            job->result.jobId = jobId;
            job->result.assetId = std::move(assetId);
            job->result.state = attempts == 3 ? MediaJobState::Failed : MediaJobState::Queued;
            job->result.priority = job->priority;
            job->result.attemptCount = attempts;
            if (attempts == 3)
                job->result.error = "Retry limit reached while the previous process was interrupted.";
            if (!m_jobs.emplace(job->result.jobId, job).second) return false;
            if (attempts < 3) m_queue.push_back(job);
            maximumId = (std::max)(maximumId, job->result.jobId);
            m_nextSequence = (std::max)(m_nextSequence, sequence + 1);
        }
        if (input.peek() != std::char_traits<char>::eof()) return false;
        if (maximumId == (std::numeric_limits<std::uint64_t>::max)()) return false;
        m_nextJobId = (std::max)(nextId, maximumId + 1);
        return true;
    }

    void MediaProcessingService::WorkerLoop() noexcept
    {
        constexpr std::uint32_t maximumAttempts = 3;
        for (;;)
        {
            std::shared_ptr<Job> job;
            {
                std::unique_lock lock(m_mutex);
                for (;;)
                {
                    if (m_stopping) return;
                    const auto now = std::chrono::steady_clock::now();
                    auto selected = m_queue.end();
                    auto nextDue = std::chrono::steady_clock::time_point::max();
                    for (auto it = m_queue.begin(); it != m_queue.end();)
                    {
                        if (!*it || (*it)->result.state != MediaJobState::Queued)
                        { it = m_queue.erase(it); continue; }
                        if ((*it)->cancelled.load(std::memory_order_relaxed))
                        {
                            (*it)->result.state = MediaJobState::Cancelled;
                            (*it)->result.error = "Cancelled before processing started.";
                            it = m_queue.erase(it);
                            continue;
                        }
                        if ((*it)->nextAttemptAt > now)
                        { nextDue = (std::min)(nextDue, (*it)->nextAttemptAt); ++it; continue; }
                        if (selected == m_queue.end() ||
                            static_cast<unsigned>((*it)->priority) > static_cast<unsigned>((*selected)->priority) ||
                            ((*it)->priority == (*selected)->priority && (*it)->sequence < (*selected)->sequence))
                            selected = it;
                        ++it;
                    }
                    if (selected != m_queue.end())
                    {
                        job = *selected;
                        m_queue.erase(selected);
                        job->result.state = MediaJobState::Running;
                        ++job->attemptCount;
                        job->result.attemptCount = job->attemptCount;
                        job->retryableFailure = false;
                        (void)PersistPendingJobsLocked();
                        break;
                    }
                    if (nextDue == std::chrono::steady_clock::time_point::max())
                        m_condition.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
                    else
                        m_condition.wait_until(lock, nextDue);
                }
            }
            Process(job);
            {
                std::scoped_lock lock(m_mutex);
                if (job->result.state == MediaJobState::Failed && job->retryableFailure &&
                    !job->cancelled.load(std::memory_order_relaxed) &&
                    job->attemptCount < maximumAttempts)
                {
                    const auto exponent = job->attemptCount - 1U;
                    const auto delay = std::chrono::milliseconds(250U * (1U << exponent));
                    job->result.state = MediaJobState::Queued;
                    job->result.error.clear();
                    job->nextAttemptAt = std::chrono::steady_clock::now() + delay;
                    job->sequence = m_nextSequence++;
                    m_queue.push_back(job);
                }
                (void)PersistPendingJobsLocked();
            }
            m_condition.notify_all();
        }
    }

    void MediaProcessingService::Process(const std::shared_ptr<Job>& job) noexcept
    {
        auto progress = [this, &job](unsigned value)
        {
            std::scoped_lock lock(m_mutex);
            job->result.progressPercent = (std::max)(job->result.progressPercent, (std::min)(value, 99U));
        };
        auto finishCancelled = [this, &job]
        {
            std::scoped_lock lock(m_mutex);
            job->result.state = MediaJobState::Cancelled;
            job->result.error = "Processing cancelled.";
        };
        try
        {
            if (job->cancelled.load(std::memory_order_acquire))
            { finishCancelled(); return; }

            std::error_code sourceSizeError;
            const auto sourceBytes = std::filesystem::file_size(job->sourcePath, sourceSizeError);
            if (sourceSizeError || sourceBytes > MaxSourceFileBytes)
            {
                std::scoped_lock lock(m_mutex);
                job->result.state = MediaJobState::Failed;
                job->result.error = "Source file is unavailable or exceeds the media processing size limit.";
                return;
            }

            AssetMetadata metadata;
            std::filesystem::path thumbnailPath, waveformPath;
            std::vector<float> waveformPeaks;
            std::vector<float> waveformRms;
            std::vector<std::string> warnings;
            std::string digest;
            if (!m_backend || !m_backend->ComputeSha256(job->sourcePath, job->cancelled, digest, progress))
            {
                if (job->cancelled.load()) { finishCancelled(); return; }
                std::scoped_lock lock(m_mutex);
                job->result.state = MediaJobState::Failed;
                job->result.error = "SHA-256 calculation failed.";
                job->retryableFailure = true;
                return;
            }
            metadata.sha256 = digest;
            progress(40);
            if (job->cancelled.load(std::memory_order_relaxed))
            { finishCancelled(); return; }

            const AssetType type = DetectAssetType(job->sourcePath);
            if (!ExtractAssetMetadata(job->sourcePath, type, metadata) &&
                type != AssetType::Model && type != AssetType::Material &&
                type != AssetType::Shader && type != AssetType::NativeMesh)
                warnings.emplace_back("The installed Windows decoder did not expose metadata for this file.");
            metadata.sha256 = digest;
            progress(60);
            if (job->cancelled.load(std::memory_order_relaxed))
            { finishCancelled(); return; }

            // The source digest and pipeline version isolate outputs from asset-ID reuse.
            // Bump this version whenever decoder settings or artifact algorithms change.
            constexpr auto pipelineVersion = "pipeline-v1";
            const auto cacheKey = digest + "-" + pipelineVersion + "-" +
                std::to_string(static_cast<unsigned>(type));
            const auto artifactDirectory = m_cacheRoot / cacheKey;
            std::error_code error;
            std::filesystem::create_directories(artifactDirectory, error);
            if (error) throw std::runtime_error("Cannot create media cache directory: " + error.message());

            if (type == AssetType::Texture)
            {
                const auto thumbnail = artifactDirectory / L"thumbnail.png";
                if (m_artifactCache.Lookup(cacheKey, "thumbnail.png", thumbnailPath))
                {
                    // Cache hit: reuse the previously validated immutable thumbnail.
                }
                else
                {
                    auto temporary = thumbnail;
                    temporary += ".tmp-" + std::to_string(job->result.jobId);
                    if (m_backend->WriteImageThumbnail(job->sourcePath, temporary, job->cancelled) &&
                        !job->cancelled.load(std::memory_order_relaxed) &&
                        m_backend->PublishAtomically(temporary, thumbnail))
                    {
                        thumbnailPath = thumbnail;
                        (void)m_artifactCache.Register(cacheKey, "thumbnail.png");
                    }
                    else
                    {
                        std::filesystem::remove(temporary, error);
                        if (!job->cancelled.load())
                            warnings.emplace_back("Image thumbnail decoding or atomic PNG publication failed.");
                    }
                }
            }
            else if (type == AssetType::Audio)
            {
                const auto waveform = artifactDirectory / L"waveform.bin";
                if (m_artifactCache.Lookup(cacheKey, "waveform.bin", waveformPath) &&
                    ReadWaveform(waveformPath, waveformPeaks, waveformRms))
                {
                    // Cache hit: restore the waveform data as well as its artifact path.
                }
                else
                {
                    waveformPath.clear();
                    auto temporary = waveform;
                    temporary += ".tmp-" + std::to_string(job->result.jobId);
                    const bool generated = BuildWaveform(job->sourcePath, temporary, job->cancelled,
                        waveformPeaks, waveformRms) ||
                        (!job->cancelled.load(std::memory_order_relaxed) &&
                         m_backend->BuildAudioWaveform(job->sourcePath, temporary, job->cancelled,
                            metadata.duration100ns, waveformPeaks, waveformRms));
                    if (generated && !job->cancelled.load(std::memory_order_relaxed) &&
                        m_backend->PublishAtomically(temporary, waveform))
                    {
                        waveformPath = waveform;
                        (void)m_artifactCache.Register(cacheKey, "waveform.bin");
                    }
                    else
                    {
                        std::filesystem::remove(temporary, error);
                        if (!job->cancelled.load())
                            warnings.emplace_back("Waveform generation or atomic publication failed: PCM WAV parsing and Media Foundation audio decoding both failed.");
                    }
                }
            }
            else if (type == AssetType::Video)
            {
                const auto thumbnail = artifactDirectory / L"thumbnail.png";
                if (m_artifactCache.Lookup(cacheKey, "thumbnail.png", thumbnailPath))
                {
                    // A prior job already published the decoded first-frame thumbnail.
                }
                else
                {
                    auto temporary = thumbnail;
                    temporary += ".tmp-" + std::to_string(job->result.jobId);
                    if (m_backend && m_backend->WriteVideoThumbnail(job->sourcePath, temporary, job->cancelled) &&
                        !job->cancelled.load(std::memory_order_relaxed) &&
                        m_backend->PublishAtomically(temporary, thumbnail))
                    {
                        thumbnailPath = thumbnail;
                        (void)m_artifactCache.Register(cacheKey, "thumbnail.png");
                    }
                    else
                    {
                        std::filesystem::remove(temporary, error);
                        if (!job->cancelled.load())
                            warnings.emplace_back("Video decoding, frame conversion, or atomic PNG publication failed.");
                    }
                }
            }

            if (job->cancelled.load(std::memory_order_relaxed))
            { finishCancelled(); return; }
            (void)m_artifactCache.EnforceQuota();
            progress(99);
            std::scoped_lock lock(m_mutex);
            if (job->cancelled.load(std::memory_order_acquire))
            {
                job->result.state = MediaJobState::Cancelled;
                job->result.error = "Processing cancelled.";
                return;
            }
            job->result.metadata = std::move(metadata);
            job->result.thumbnailPath = std::move(thumbnailPath);
            job->result.waveformPath = std::move(waveformPath);
            job->result.waveformPeaks = std::move(waveformPeaks);
            job->result.waveformRms = std::move(waveformRms);
            job->result.warnings = std::move(warnings);
            job->result.progressPercent = 100;
            job->result.state = MediaJobState::Completed;
        }
        catch (const std::exception& exception)
        {
            std::scoped_lock lock(m_mutex);
            if (job->cancelled.load(std::memory_order_acquire))
            {
                job->result.state = MediaJobState::Cancelled;
                job->result.error = "Processing cancelled.";
                return;
            }
            job->result.state = MediaJobState::Failed;
            job->result.error = exception.what();
            job->retryableFailure = true;
        }
        catch (...)
        {
            std::scoped_lock lock(m_mutex);
            if (job->cancelled.load(std::memory_order_acquire))
            {
                job->result.state = MediaJobState::Cancelled;
                job->result.error = "Processing cancelled.";
                return;
            }
            job->result.state = MediaJobState::Failed;
            job->result.error = "Unknown media processing failure.";
            job->retryableFailure = true;
        }
    }
}
