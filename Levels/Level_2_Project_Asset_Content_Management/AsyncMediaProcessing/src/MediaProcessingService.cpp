#include "GPlatform/Project/MediaProcessingService.hpp"
#include "GPlatform/Project/MediaMetadataExtractor.hpp"
#include "GPlatform/Media/MediaFoundationDecoder.hpp"

#include <Windows.h>
#include <bcrypt.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <stdexcept>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>

namespace GPlatform::Project
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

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

        bool PublishAtomically(const std::filesystem::path& temporary,
            const std::filesystem::path& destination)
        {
            if (MoveFileExW(temporary.c_str(), destination.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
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

        bool ComputeSha256(const std::filesystem::path& path, const std::atomic_bool& cancelled,
            std::string& output, const auto& progress)
        {
            BCRYPT_ALG_HANDLE algorithm = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            DWORD objectLength = 0, resultLength = 0;
            std::vector<UCHAR> object;
            std::array<UCHAR, 32> digest{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                return false;
            const auto close = [&]
            {
                if (hash) BCryptDestroyHash(hash);
                if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
            };
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &resultLength, 0) < 0 ||
                objectLength == 0)
            { close(); return false; }
            object.resize(objectLength);
            if (BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) < 0)
            { close(); return false; }

            std::error_code sizeError;
            const auto totalBytes = std::filesystem::file_size(path, sizeError);
            std::ifstream input(path, std::ios::binary);
            if (!input) { close(); return false; }
            std::array<char, 1024 * 1024> buffer{};
            std::uint64_t processed = 0;
            while (input)
            {
                if (cancelled.load(std::memory_order_relaxed)) { close(); return false; }
                input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count > 0)
                {
                    if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                        static_cast<ULONG>(count), 0) < 0)
                    { close(); return false; }
                    processed += static_cast<std::uint64_t>(count);
                    if (!sizeError && totalBytes != 0)
                        progress(static_cast<unsigned>(std::min<std::uint64_t>(35, processed * 35 / totalBytes)));
                }
            }
            if (!input.eof() || cancelled.load(std::memory_order_relaxed) ||
                BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            { close(); return false; }
            close();
            static constexpr char digits[] = "0123456789abcdef";
            output.resize(digest.size() * 2);
            for (std::size_t i = 0; i < digest.size(); ++i)
            {
                output[i * 2] = digits[digest[i] >> 4];
                output[i * 2 + 1] = digits[digest[i] & 0x0f];
            }
            progress(35);
            return true;
        }

        bool WritePngThumbnail(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled)
        {
            if (cancelled.load(std::memory_order_relaxed)) return false;
            const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            const bool uninitialize = SUCCEEDED(initialized);
            if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE) return false;
            struct ComCleanup { bool active; ~ComCleanup() { if (active) CoUninitialize(); } } cleanup{uninitialize};

            ComPtr<IWICImagingFactory> factory;
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            ComPtr<IWICBitmapScaler> scaler;
            ComPtr<IWICFormatConverter> converter;
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapEncoder> encoder;
            ComPtr<IWICBitmapFrameEncode> frameEncoder;
            ComPtr<IPropertyBag2> properties;
            if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(&factory))) ||
                FAILED(factory->CreateDecoderFromFilename(source.c_str(), nullptr, GENERIC_READ,
                    WICDecodeMetadataCacheOnLoad, &decoder)) ||
                FAILED(decoder->GetFrame(0, &frame))) return false;

            UINT width = 0, height = 0;
            if (FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0 ||
                width > 32768 || height > 32768) return false;
            constexpr UINT maxDimension = 512;
            const double scale = std::min(1.0, static_cast<double>(maxDimension) /
                static_cast<double>((std::max)(width, height)));
            const UINT targetWidth = (std::max)(1U, static_cast<UINT>(std::lround(width * scale)));
            const UINT targetHeight = (std::max)(1U, static_cast<UINT>(std::lround(height * scale)));
            const std::uint64_t bytes = static_cast<std::uint64_t>(targetWidth) * targetHeight * 4;
            if (bytes > 4ULL * 1024ULL * 1024ULL || cancelled.load(std::memory_order_relaxed)) return false;

            if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
                FAILED(scaler->Initialize(frame.Get(), targetWidth, targetHeight, WICBitmapInterpolationModeFant)) ||
                FAILED(factory->CreateFormatConverter(&converter)) ||
                FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppBGRA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) ||
                FAILED(factory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromFilename(destination.c_str(), GENERIC_WRITE)) ||
                FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
                FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
                FAILED(encoder->CreateNewFrame(&frameEncoder, &properties)) ||
                FAILED(frameEncoder->Initialize(properties.Get()) ) ||
                FAILED(frameEncoder->SetSize(targetWidth, targetHeight)) ||
                FAILED(frameEncoder->SetPixelFormat(&GUID_WICPixelFormat32bppBGRA)) ||
                FAILED(frameEncoder->WriteSource(converter.Get(), nullptr)) ||
                FAILED(frameEncoder->Commit()) || FAILED(encoder->Commit())) return false;
            return !cancelled.load(std::memory_order_relaxed);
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

        bool BuildDecodedWaveform(const std::filesystem::path& source,
            const std::filesystem::path& destination, const std::atomic_bool& cancelled,
            std::uint64_t duration100ns, std::vector<float>& peaks, std::vector<float>& rms)
        {
            using namespace GPlatform::Media;
            MediaFoundationDecoder decoder;
            DecoderConfig config;
            config.kind = DecoderStreamKind::Audio;
            config.queueCapacity = 16;
            config.audioOutputSampleRate = 0;
            config.audioOutputChannels = 0;
            if (!decoder.Open(source, config)) return false;
            if (duration100ns == 0) { decoder.Close(); return false; }
            constexpr std::size_t bucketCount = 512;
            peaks.assign(bucketCount, 0.0f);
            rms.assign(bucketCount, 0.0f);
            std::vector<double> squareSums(bucketCount, 0.0);
            std::vector<std::uint64_t> sampleCounts(bucketCount, 0);
            std::uint32_t sampleRate = 0, channels = 0;
            std::uint64_t observedEnd100ns = 0;
            DecodedSample decoded;
            while (!cancelled.load(std::memory_order_relaxed))
            {
                if (!decoder.WaitPopSample(decoded, std::chrono::milliseconds(250)))
                {
                    const auto status = decoder.GetStatus();
                    if (status.state == DecoderState::EndOfStream || status.state == DecoderState::Closed) break;
                    if (status.state == DecoderState::Failed) { decoder.Close(); return false; }
                    continue;
                }
                if (decoded.kind != DecoderStreamKind::Audio || decoded.sampleRate == 0 ||
                    decoded.channels == 0 || decoded.channels > 32 ||
                    decoded.data.empty() || decoded.data.size() % (sizeof(float) * decoded.channels) != 0)
                { decoder.Close(); return false; }
                sampleRate = decoded.sampleRate;
                channels = decoded.channels;
                const auto frames = decoded.data.size() / (sizeof(float) * channels);
                const auto blockDuration = decoded.duration > 0 ? static_cast<std::uint64_t>(decoded.duration) :
                    static_cast<std::uint64_t>((static_cast<long double>(frames) * 10000000.0L) / sampleRate);
                observedEnd100ns = (std::max)(observedEnd100ns,
                    static_cast<std::uint64_t>(decoded.presentationTime) + blockDuration);
                const auto totalDuration = duration100ns ? duration100ns : observedEnd100ns;
                const auto* values = reinterpret_cast<const float*>(decoded.data.data());
                for (std::size_t frame = 0; frame < frames; ++frame)
                {
                    const auto time = static_cast<std::uint64_t>(decoded.presentationTime) +
                        static_cast<std::uint64_t>((static_cast<long double>(frame) * 10000000.0L) / sampleRate);
                    const auto bucket = static_cast<std::size_t>(std::min<std::uint64_t>(
                        bucketCount - 1, totalDuration ? (time * bucketCount) / totalDuration : 0));
                    for (std::uint32_t channel = 0; channel < channels; ++channel)
                    {
                        const float value = values[frame * channels + channel];
                        if (!std::isfinite(value)) continue;
                        peaks[bucket] = (std::max)(peaks[bucket], std::abs(value));
                        squareSums[bucket] += static_cast<double>(value) * value;
                        ++sampleCounts[bucket];
                    }
                }
            }
            const auto finalStatus = decoder.GetStatus();
            decoder.Close();
            if (cancelled.load(std::memory_order_relaxed)) { peaks.clear(); rms.clear(); return false; }
            if (finalStatus.state == DecoderState::Failed || sampleRate == 0 || channels == 0)
            { peaks.clear(); rms.clear(); return false; }
            for (std::size_t i = 0; i < bucketCount; ++i)
                rms[i] = sampleCounts[i] ? static_cast<float>(std::sqrt(squareSums[i] / sampleCounts[i])) : 0.0f;
            const auto duration = duration100ns ? duration100ns : observedEnd100ns;
            std::ofstream output(destination, std::ios::binary | std::ios::trunc);
            if (!output) { peaks.clear(); rms.clear(); return false; }
            constexpr char magic[] = "GPLATFORM_WAVEFORM_2";
            output.write(magic, sizeof(magic));
            const auto count = static_cast<std::uint32_t>(bucketCount);
            output.write(reinterpret_cast<const char*>(&sampleRate), sizeof(sampleRate));
            output.write(reinterpret_cast<const char*>(&channels), sizeof(channels));
            output.write(reinterpret_cast<const char*>(&duration), sizeof(duration));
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
    };

    MediaProcessingService::~MediaProcessingService()
    {
        Shutdown();
    }

    bool MediaProcessingService::Start(const std::filesystem::path& projectRoot,
        const std::filesystem::path& assetDirectory, std::size_t workerCount)
    {
        std::unique_lock lock(m_mutex);
        if (m_accepting || !m_workers.empty()) return false;
        std::error_code error;
        m_projectRoot = std::filesystem::weakly_canonical(projectRoot, error);
        if (error || m_projectRoot.empty()) return false;
        m_assetRoot = std::filesystem::weakly_canonical(m_projectRoot / assetDirectory, error);
        if (error || !IsWithin(m_assetRoot, m_projectRoot)) return false;
        m_cacheRoot = m_projectRoot / L".gplatform-media-cache";
        if (!m_artifactCache.Start(m_cacheRoot)) return false;

        const auto hardware = static_cast<std::size_t>(std::thread::hardware_concurrency());
        const auto requested = workerCount == 0 ? (hardware > 1 ? hardware - 1 : 1) : workerCount;
        const auto count = std::clamp(requested, std::size_t{1}, std::size_t{8});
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

    std::uint64_t MediaProcessingService::Enqueue(const AssetRecord& asset)
    {
        if (!IsSafeAssetId(asset.id)) return 0;
        std::error_code error;
        const auto source = std::filesystem::weakly_canonical(m_projectRoot / asset.relativePath, error);
        if (error || !IsWithin(source, m_assetRoot) ||
            !std::filesystem::is_regular_file(source, error) || error) return 0;

        auto job = std::make_shared<Job>();
        job->sourcePath = source;
        {
            std::scoped_lock lock(m_mutex);
            if (!m_accepting || m_stopping || m_jobs.size() >= 4096 || m_queue.size() >= 1024) return 0;
            for (const auto& [existingId, existing] : m_jobs)
            {
                if (existing->result.assetId == asset.id &&
                    (existing->result.state == MediaJobState::Queued ||
                     existing->result.state == MediaJobState::Running))
                    return existingId;
            }
            job->result.jobId = m_nextJobId++;
            if (job->result.jobId == 0) job->result.jobId = m_nextJobId++;
            job->result.assetId = asset.id;
            job->result.state = MediaJobState::Queued;
            m_jobs.emplace(job->result.jobId, job);
            m_queue.push_back(job);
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
        job.cancelled.store(true, std::memory_order_relaxed);
        if (job.result.state == MediaJobState::Queued)
        {
            job.result.state = MediaJobState::Cancelled;
            job.result.error = "Cancelled before processing started.";
        }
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
        {
            std::scoped_lock lock(m_mutex);
            if (m_workers.empty()) { m_accepting = false; m_stopping = false; return; }
            m_accepting = false;
            m_stopping = true;
            for (auto& [id, job] : m_jobs)
            {
                (void)id;
                if (job->result.state == MediaJobState::Queued ||
                    job->result.state == MediaJobState::Running)
                    job->cancelled.store(true, std::memory_order_relaxed);
                if (job->result.state == MediaJobState::Queued)
                {
                    job->result.state = MediaJobState::Cancelled;
                    job->result.error = "Cancelled during service shutdown.";
                }
            }
        }
        m_condition.notify_all();
        for (auto& worker : m_workers) if (worker.joinable()) worker.join();
        std::scoped_lock lock(m_mutex);
        m_workers.clear();
        m_queue.clear();
        m_stopping = false;
        m_artifactCache.Shutdown();
    }

    void MediaProcessingService::WorkerLoop() noexcept
    {
        for (;;)
        {
            std::shared_ptr<Job> job;
            {
                std::unique_lock lock(m_mutex);
                m_condition.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
                while (!m_queue.empty())
                {
                    job = std::move(m_queue.front());
                    m_queue.pop_front();
                    if (job && job->result.state == MediaJobState::Queued) break;
                    job.reset();
                }
                if (!job)
                {
                    if (m_stopping) return;
                    continue;
                }
                job->result.state = MediaJobState::Running;
            }
            Process(job);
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
            if (job->cancelled.load(std::memory_order_relaxed))
            { finishCancelled(); return; }

            AssetMetadata metadata;
            std::filesystem::path thumbnailPath, waveformPath;
            std::vector<float> waveformPeaks;
            std::vector<float> waveformRms;
            std::vector<std::string> warnings;
            std::string digest;
            if (!ComputeSha256(job->sourcePath, job->cancelled, digest, progress))
            {
                if (job->cancelled.load()) { finishCancelled(); return; }
                std::scoped_lock lock(m_mutex);
                job->result.state = MediaJobState::Failed;
                job->result.error = "SHA-256 calculation failed.";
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
                    if (WritePngThumbnail(job->sourcePath, temporary, job->cancelled) &&
                        !job->cancelled.load(std::memory_order_relaxed) &&
                        PublishAtomically(temporary, thumbnail))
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
                         BuildDecodedWaveform(job->sourcePath, temporary, job->cancelled,
                            metadata.duration100ns, waveformPeaks, waveformRms));
                    if (generated && !job->cancelled.load(std::memory_order_relaxed) &&
                        PublishAtomically(temporary, waveform))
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
                warnings.emplace_back("Video frame thumbnail generation is not yet implemented.");

            if (job->cancelled.load(std::memory_order_relaxed))
            { finishCancelled(); return; }
            (void)m_artifactCache.EnforceQuota();
            progress(99);
            std::scoped_lock lock(m_mutex);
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
            job->result.state = MediaJobState::Failed;
            job->result.error = exception.what();
        }
        catch (...)
        {
            std::scoped_lock lock(m_mutex);
            job->result.state = MediaJobState::Failed;
            job->result.error = "Unknown media processing failure.";
        }
    }
}
