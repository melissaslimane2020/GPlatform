#include "GPlatform/Project/MediaProcessingService.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace
{
    void Require(bool condition)
    {
        if (!condition) throw std::runtime_error("Media processing regression failed.");
    }

    template<class T>
    void Write(std::ofstream& output, T value)
    {
        output.write(reinterpret_cast<const char*>(&value), sizeof(value));
    }

    void AppendU16(std::vector<unsigned char>& bytes, std::uint16_t value)
    {
        bytes.push_back(static_cast<unsigned char>(value & 0xff));
        bytes.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
    }

    void AppendU32(std::vector<unsigned char>& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<unsigned char>((value >> shift) & 0xff));
    }

    void AppendFourCC(std::vector<unsigned char>& bytes, const char (&value)[5])
    {
        bytes.insert(bytes.end(), value, value + 4);
    }

    std::size_t BeginList(std::vector<unsigned char>& bytes, const char (&kind)[5])
    {
        AppendFourCC(bytes, "LIST");
        const auto sizeOffset = bytes.size();
        AppendU32(bytes, 0);
        AppendFourCC(bytes, kind);
        return sizeOffset;
    }

    void EndChunk(std::vector<unsigned char>& bytes, std::size_t sizeOffset)
    {
        const auto size = static_cast<std::uint32_t>(bytes.size() - sizeOffset - 4);
        for (unsigned i = 0; i < 4; ++i)
            bytes[sizeOffset + i] = static_cast<unsigned char>((size >> (i * 8)) & 0xff);
    }

    void AppendChunk(std::vector<unsigned char>& bytes, const char (&id)[5],
        const std::vector<unsigned char>& payload)
    {
        AppendFourCC(bytes, id);
        AppendU32(bytes, static_cast<std::uint32_t>(payload.size()));
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        if (payload.size() & 1U) bytes.push_back(0);
    }

    void WriteUncompressedAvi(const std::filesystem::path& path)
    {
        constexpr std::uint32_t width = 32, height = 24, frameCount = 2;
        constexpr std::uint32_t stride = (width * 3U + 3U) & ~3U;
        constexpr std::uint32_t imageBytes = stride * height;
        std::vector<unsigned char> bytes;
        AppendFourCC(bytes, "RIFF");
        AppendU32(bytes, 0);
        AppendFourCC(bytes, "AVI ");

        const auto hdrl = BeginList(bytes, "hdrl");
        std::vector<unsigned char> avih;
        AppendU32(avih, 33333); AppendU32(avih, 0); AppendU32(avih, 0);
        AppendU32(avih, 0); AppendU32(avih, frameCount); AppendU32(avih, 0);
        AppendU32(avih, 1); AppendU32(avih, imageBytes); AppendU32(avih, width);
        AppendU32(avih, height);
        for (unsigned i = 0; i < 4; ++i) AppendU32(avih, 0);
        AppendChunk(bytes, "avih", avih);

        const auto strl = BeginList(bytes, "strl");
        std::vector<unsigned char> strh;
        AppendFourCC(strh, "vids"); AppendFourCC(strh, "DIB ");
        AppendU32(strh, 0); AppendU16(strh, 0); AppendU16(strh, 0);
        AppendU32(strh, 0); AppendU32(strh, 1); AppendU32(strh, 30);
        AppendU32(strh, 0); AppendU32(strh, frameCount); AppendU32(strh, imageBytes);
        AppendU32(strh, 0xffffffffU); AppendU32(strh, 0);
        AppendU16(strh, 0); AppendU16(strh, 0);
        AppendU16(strh, static_cast<std::uint16_t>(width));
        AppendU16(strh, static_cast<std::uint16_t>(height));
        AppendChunk(bytes, "strh", strh);

        std::vector<unsigned char> strf;
        AppendU32(strf, 40); AppendU32(strf, width); AppendU32(strf, height);
        AppendU16(strf, 1); AppendU16(strf, 24); AppendU32(strf, 0);
        AppendU32(strf, imageBytes); AppendU32(strf, 0); AppendU32(strf, 0);
        AppendU32(strf, 0); AppendU32(strf, 0);
        AppendChunk(bytes, "strf", strf);
        EndChunk(bytes, strl);
        EndChunk(bytes, hdrl);

        const auto movi = BeginList(bytes, "movi");
        for (std::uint32_t frame = 0; frame < frameCount; ++frame)
        {
            std::vector<unsigned char> pixels(imageBytes, 0);
            for (std::uint32_t y = 0; y < height; ++y)
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    const auto offset = static_cast<std::size_t>(y * stride + x * 3U);
                    pixels[offset] = static_cast<unsigned char>(frame ? 20 : 230);
                    pixels[offset + 1] = static_cast<unsigned char>((x * 7U) & 0xffU);
                    pixels[offset + 2] = static_cast<unsigned char>((y * 9U) & 0xffU);
                }
            AppendChunk(bytes, "00db", pixels);
        }
        EndChunk(bytes, movi);
        const auto riffSize = static_cast<std::uint32_t>(bytes.size() - 8);
        for (unsigned i = 0; i < 4; ++i)
            bytes[4 + i] = static_cast<unsigned char>((riffSize >> (i * 8)) & 0xff);
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(output));
        output.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
        Require(static_cast<bool>(output));
    }

    bool IsDecodablePng(const std::filesystem::path& path)
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool uninitialize = SUCCEEDED(com);
        if (FAILED(com) && com != RPC_E_CHANGED_MODE) return false;
        struct Cleanup { bool active; ~Cleanup() { if (active) CoUninitialize(); } } cleanup{uninitialize};
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnLoad, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame))) return false;
        UINT width = 0, height = 0;
        if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
            width > 512 || height > 512) return false;
        const UINT stride = width * 4U;
        std::vector<BYTE> pixels(static_cast<std::size_t>(stride) * height);
        if (FAILED(frame->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data())))
            return false;
        for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
            if (pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0) return true;
        return false;
    }

    class RetryBackend final : public GPlatform::Project::IMediaProcessingBackend
    {
    public:
        RetryBackend() : m_inner(GPlatform::Project::CreateDefaultMediaProcessingBackend()) {}
        bool ComputeSha256(const std::filesystem::path& source, const std::atomic_bool& cancelled,
            std::string& digest, const std::function<void(unsigned)>& progress) override
        {
            if (m_calls.fetch_add(1) < 2) return false;
            return m_inner->ComputeSha256(source, cancelled, digest, progress);
        }
        bool WriteImageThumbnail(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c) override
        { return m_inner->WriteImageThumbnail(s, d, c); }
        bool BuildAudioWaveform(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c,
            std::uint64_t duration, std::vector<float>& p, std::vector<float>& rms) override
        { return m_inner->BuildAudioWaveform(s, d, c, duration, p, rms); }
        bool WriteVideoThumbnail(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c) override
        { return m_inner->WriteVideoThumbnail(s, d, c); }
        bool PublishAtomically(const std::filesystem::path& s, const std::filesystem::path& d) override
        { return m_inner->PublishAtomically(s, d); }
    private:
        std::unique_ptr<GPlatform::Project::IMediaProcessingBackend> m_inner;
        std::atomic<unsigned> m_calls{0};
    };

    class GatedBackend final : public GPlatform::Project::IMediaProcessingBackend
    {
    public:
        GatedBackend() : m_inner(GPlatform::Project::CreateDefaultMediaProcessingBackend()) {}
        bool ComputeSha256(const std::filesystem::path& source, const std::atomic_bool& cancelled,
            std::string& digest, const std::function<void(unsigned)>& progress) override
        {
            {
                std::unique_lock lock(m_mutex);
                m_order.push_back(source.filename().string());
                if (!m_entered)
                {
                    m_entered = true;
                    m_condition.notify_all();
                    while (!m_released && !cancelled.load(std::memory_order_acquire))
                        m_condition.wait_for(lock, std::chrono::milliseconds(10));
                    if (cancelled.load(std::memory_order_acquire)) return false;
                }
            }
            return m_inner->ComputeSha256(source, cancelled, digest, progress);
        }
        void WaitForFirstJob()
        {
            std::unique_lock lock(m_mutex);
            Require(m_condition.wait_for(lock, std::chrono::seconds(5), [this] { return m_entered; }));
        }
        void Release()
        {
            std::scoped_lock lock(m_mutex);
            m_released = true;
            m_condition.notify_all();
        }
        std::vector<std::string> Order() const
        {
            std::scoped_lock lock(m_mutex);
            return m_order;
        }
        bool WriteImageThumbnail(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c) override
        { return m_inner->WriteImageThumbnail(s, d, c); }
        bool BuildAudioWaveform(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c,
            std::uint64_t duration, std::vector<float>& p, std::vector<float>& rms) override
        { return m_inner->BuildAudioWaveform(s, d, c, duration, p, rms); }
        bool WriteVideoThumbnail(const std::filesystem::path& s, const std::filesystem::path& d, const std::atomic_bool& c) override
        { return m_inner->WriteVideoThumbnail(s, d, c); }
        bool PublishAtomically(const std::filesystem::path& s, const std::filesystem::path& d) override
        { return m_inner->PublishAtomically(s, d); }
    private:
        std::unique_ptr<GPlatform::Project::IMediaProcessingBackend> m_inner;
        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        bool m_entered = false, m_released = false;
        std::vector<std::string> m_order;
    };

    void WriteWave(const std::filesystem::path& path, std::int16_t amplitude = 16384)
    {
        constexpr std::uint16_t channels = 1;
        constexpr std::uint32_t sampleRate = 8000;
        constexpr std::uint16_t bits = 16;
        constexpr std::uint32_t frames = 800;
        constexpr std::uint32_t dataBytes = frames * channels * (bits / 8);
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(output));
        output.write("RIFF", 4);
        Write(output, static_cast<std::uint32_t>(36 + dataBytes));
        output.write("WAVEfmt ", 8);
        Write(output, std::uint32_t{16});
        Write(output, std::uint16_t{1});
        Write(output, channels);
        Write(output, sampleRate);
        Write(output, sampleRate * channels * (bits / 8));
        Write(output, static_cast<std::uint16_t>(channels * (bits / 8)));
        Write(output, bits);
        output.write("data", 4);
        Write(output, dataBytes);
        for (std::uint32_t frame = 0; frame < frames; ++frame)
        {
            const auto sample = static_cast<std::int16_t>((frame / 40) % 2 == 0 ? amplitude : -amplitude);
            Write(output, sample);
        }
        Require(static_cast<bool>(output));
    }
}

int main()
{
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / L"GPlatformMediaProcessingTests";
    std::error_code error;
    fs::remove_all(root, error);
    fs::create_directories(root / L"Assets", error);
    Require(!error);
    const auto wav = root / L"Assets" / L"fixture.wav";
    WriteWave(wav);

    GPlatform::Project::AssetRecord asset{};
    asset.id = "media-processing-test-asset";
    asset.relativePath = fs::path(L"Assets") / L"fixture.wav";
    asset.type = GPlatform::Project::AssetType::Audio;
    asset.sizeBytes = fs::file_size(wav);

    GPlatform::Project::MediaProcessingService service;
    Require(service.Start(root, fs::path(L"Assets"), 1));
    const auto jobId = service.Enqueue(asset);
    Require(jobId != 0);

    GPlatform::Project::MediaProcessingSnapshot snapshot;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        Require(service.GetSnapshot(jobId, snapshot));
        if (snapshot.state == GPlatform::Project::MediaJobState::Completed ||
            snapshot.state == GPlatform::Project::MediaJobState::Failed ||
            snapshot.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);

    Require(snapshot.state == GPlatform::Project::MediaJobState::Completed);
    Require(snapshot.progressPercent == 100);
    Require(snapshot.metadata.sha256.size() == 64);
    Require(!snapshot.waveformPath.empty() && fs::is_regular_file(snapshot.waveformPath));
    Require(snapshot.waveformPeaks.size() == 512);
    Require(*std::max_element(snapshot.waveformPeaks.begin(), snapshot.waveformPeaks.end()) > 0.4f);

    GPlatform::Project::MediaAssetReference reference;
    Require(service.GetAssetReference(jobId, reference));
    Require(reference.assetId == asset.id);
    Require(reference.sourcePath == fs::weakly_canonical(wav));
    Require(reference.waveformPath == snapshot.waveformPath);
    Require(snapshot.waveformPath.parent_path().parent_path().filename() == L".gplatform-media-cache");
    Require(snapshot.waveformPath.parent_path().filename().string().find(snapshot.metadata.sha256) == 0);

    const auto firstDigest = snapshot.metadata.sha256;
    const auto firstWaveform = snapshot.waveformPath;

    // A second job with identical bytes reuses the same validated waveform artifact.
    const auto cachedJobId = service.Enqueue(asset);
    Require(cachedJobId != 0 && cachedJobId != jobId);
    const auto cachedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        Require(service.GetSnapshot(cachedJobId, snapshot));
        if (snapshot.state == GPlatform::Project::MediaJobState::Completed ||
            snapshot.state == GPlatform::Project::MediaJobState::Failed ||
            snapshot.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < cachedDeadline);
    Require(snapshot.state == GPlatform::Project::MediaJobState::Completed);
    Require(snapshot.waveformPath == firstWaveform);

    // Reusing the same Asset Registry ID after changing source bytes must not reuse stale output.
    WriteWave(wav, 8192);
    const auto secondJobId = service.Enqueue(asset);
    Require(secondJobId != 0 && secondJobId != jobId);
    const auto secondDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        Require(service.GetSnapshot(secondJobId, snapshot));
        if (snapshot.state == GPlatform::Project::MediaJobState::Completed ||
            snapshot.state == GPlatform::Project::MediaJobState::Failed ||
            snapshot.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < secondDeadline);
    Require(snapshot.state == GPlatform::Project::MediaJobState::Completed);
    Require(snapshot.metadata.sha256 != firstDigest);
    Require(snapshot.waveformPath != firstWaveform);
    Require(fs::is_regular_file(snapshot.waveformPath));
    Require(snapshot.waveformPath.parent_path().parent_path().filename() == L".gplatform-media-cache");
    Require(snapshot.waveformPath.parent_path().filename().string().find(snapshot.metadata.sha256) == 0);


    // Quota eviction removes least-recently-used cache artifacts when the byte budget is exceeded.
    const auto quotaRoot = root / L"QuotaCache";
    GPlatform::Project::MediaArtifactCache quotaCache;
    Require(quotaCache.Start(quotaRoot, {3, 1}));
    fs::create_directories(quotaRoot / "old");
    const auto oldArtifact = quotaRoot / "old" / "artifact.bin";
    { std::ofstream out(oldArtifact, std::ios::binary); out << "old"; }
    Require(quotaCache.Register("old", "artifact.bin"));
    fs::last_write_time(oldArtifact, fs::file_time_type::clock::now() - std::chrono::hours(2));
    fs::create_directories(quotaRoot / "new");
    const auto newArtifact = quotaRoot / "new" / "artifact.bin";
    { std::ofstream out(newArtifact, std::ios::binary); out << "new"; }
    Require(quotaCache.Register("new", "artifact.bin"));
    Require(quotaCache.EnforceQuota());
    Require(!fs::exists(oldArtifact));
    Require(fs::exists(newArtifact));
    Require(quotaCache.GetStatistics().evictions >= 1);
    quotaCache.Shutdown();

    // A real uncompressed AVI is synthesized in the test, decoded by Media Foundation,
    // and the published thumbnail is reopened by WIC to prove it is a valid PNG.
    const auto avi = root / L"Assets" / L"fixture.avi";
    WriteUncompressedAvi(avi);
    GPlatform::Project::AssetRecord videoAsset{};
    videoAsset.id = "media-processing-video-test";
    videoAsset.relativePath = fs::path(L"Assets") / L"fixture.avi";
    videoAsset.type = GPlatform::Project::AssetType::Video;
    videoAsset.sizeBytes = fs::file_size(avi);
    const auto videoJobId = service.Enqueue(videoAsset);
    Require(videoJobId != 0);
    const auto videoDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    do
    {
        Require(service.GetSnapshot(videoJobId, snapshot));
        if (snapshot.state == GPlatform::Project::MediaJobState::Completed ||
            snapshot.state == GPlatform::Project::MediaJobState::Failed ||
            snapshot.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < videoDeadline);
    Require(snapshot.state == GPlatform::Project::MediaJobState::Completed);
    Require(!snapshot.thumbnailPath.empty() && fs::is_regular_file(snapshot.thumbnailPath));
    Require(IsDecodablePng(snapshot.thumbnailPath));

    // Exercise Media Foundation teardown after a late failure (the decoded sample
    // has been locked and converted, but WIC cannot create the destination stream).
    // A successful retry on the same backend proves startup/shutdown is balanced.
    auto nativeBackend = GPlatform::Project::CreateDefaultMediaProcessingBackend();
    std::atomic_bool notCancelled{false};
    const auto missingOutput = root / L"missing-output-directory" / L"failed.png";
    for (unsigned attempt = 0; attempt < 3; ++attempt)
        Require(!nativeBackend->WriteVideoThumbnail(avi, missingOutput, notCancelled));
    const auto recoveredThumbnail = root / L"Assets" / L"recovered-thumbnail.png";
    for (unsigned attempt = 0; attempt < 3; ++attempt)
    {
        Require(nativeBackend->WriteVideoThumbnail(avi, recoveredThumbnail, notCancelled));
        Require(IsDecodablePng(recoveredThumbnail));
        fs::remove(recoveredThumbnail, error);
        Require(!error);
    }

    // Deterministic scheduler test: hold the first worker, enqueue three priorities,
    // then verify that ready jobs are dispatched Critical > High > Low.
    const auto schedulerRoot = root / L"Scheduler";
    fs::create_directories(schedulerRoot / L"Assets");
    const auto blockerPath = schedulerRoot / L"Assets" / L"blocker.wav";
    const auto lowPath = schedulerRoot / L"Assets" / L"low.wav";
    const auto highPath = schedulerRoot / L"Assets" / L"high.wav";
    const auto criticalPath = schedulerRoot / L"Assets" / L"critical.wav";
    WriteWave(blockerPath); WriteWave(lowPath); WriteWave(highPath); WriteWave(criticalPath);
    auto makeRecord = [](const fs::path& file, const std::string& id)
    {
        GPlatform::Project::AssetRecord value{};
        value.id = id;
        value.relativePath = fs::path(L"Assets") / file.filename();
        value.type = GPlatform::Project::AssetType::Audio;
        value.sizeBytes = fs::file_size(file);
        return value;
    };
    auto gatedBackend = std::make_unique<GatedBackend>();
    auto* gatedControl = gatedBackend.get();
    GPlatform::Project::MediaProcessingService scheduler(std::move(gatedBackend));
    Require(scheduler.Start(schedulerRoot, fs::path(L"Assets"), 1));
    const auto blockerId = scheduler.Enqueue(makeRecord(blockerPath, "scheduler-blocker"));
    Require(blockerId != 0);
    gatedControl->WaitForFirstJob();
    const auto lowId = scheduler.Enqueue(makeRecord(lowPath, "scheduler-low"),
        GPlatform::Project::MediaJobPriority::Low);
    const auto highId = scheduler.Enqueue(makeRecord(highPath, "scheduler-high"),
        GPlatform::Project::MediaJobPriority::High);
    const auto criticalId = scheduler.Enqueue(makeRecord(criticalPath, "scheduler-critical"),
        GPlatform::Project::MediaJobPriority::Critical);
    Require(lowId && highId && criticalId);
    gatedControl->Release();
    const auto schedulerDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    for (;;)
    {
        GPlatform::Project::MediaProcessingSnapshot a{}, b{}, c{};
        Require(scheduler.GetSnapshot(lowId, a) && scheduler.GetSnapshot(highId, b) &&
            scheduler.GetSnapshot(criticalId, c));
        if (a.state == GPlatform::Project::MediaJobState::Completed &&
            b.state == GPlatform::Project::MediaJobState::Completed &&
            c.state == GPlatform::Project::MediaJobState::Completed) break;
        Require(std::chrono::steady_clock::now() < schedulerDeadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const auto dispatchOrder = gatedControl->Order();
    Require(dispatchOrder.size() >= 4);
    Require(dispatchOrder[0] == "blocker.wav");
    Require(dispatchOrder[1] == "critical.wav");
    Require(dispatchOrder[2] == "high.wav");
    Require(dispatchOrder[3] == "low.wav");
    scheduler.Shutdown();

    // Cancellation while a backend is blocked must release the worker, remove queued
    // work immediately, and never allow the completion path to overwrite Cancelled.
    const auto cancellationRoot = root / L"Cancellation";
    fs::create_directories(cancellationRoot / L"Assets");
    const auto cancellationBlocker = cancellationRoot / L"Assets" / L"blocker.wav";
    WriteWave(cancellationBlocker);
    auto cancellationBackend = std::make_unique<GatedBackend>();
    auto* cancellationControl = cancellationBackend.get();
    GPlatform::Project::MediaProcessingService cancellationService(std::move(cancellationBackend));
    Require(cancellationService.Start(cancellationRoot, fs::path(L"Assets"), 1));
    const auto runningCancelId = cancellationService.Enqueue(
        makeRecord(cancellationBlocker, "running-cancel"));
    Require(runningCancelId != 0);
    cancellationControl->WaitForFirstJob();

    const auto queuedCancelPath = cancellationRoot / L"Assets" / L"queued-cancel.wav";
    WriteWave(queuedCancelPath);
    const auto queuedCancelId = cancellationService.Enqueue(
        makeRecord(queuedCancelPath, "queued-cancel"));
    Require(queuedCancelId != 0 && cancellationService.PendingCount() == 1);
    Require(cancellationService.Cancel(queuedCancelId));
    Require(cancellationService.PendingCount() == 0);
    GPlatform::Project::MediaProcessingSnapshot cancelledQueued{};
    Require(cancellationService.GetSnapshot(queuedCancelId, cancelledQueued));
    Require(cancelledQueued.state == GPlatform::Project::MediaJobState::Cancelled);

    Require(cancellationService.Cancel(runningCancelId));
    const auto cancellationDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    GPlatform::Project::MediaProcessingSnapshot cancelledRunning{};
    do
    {
        Require(cancellationService.GetSnapshot(runningCancelId, cancelledRunning));
        if (cancelledRunning.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < cancellationDeadline);
    Require(cancelledRunning.state == GPlatform::Project::MediaJobState::Cancelled);
    Require(cancelledRunning.thumbnailPath.empty() && cancelledRunning.waveformPath.empty());
    cancellationService.Shutdown();

    // A stalled worker cannot cause unbounded queue growth. Cancelling queued work
    // returns capacity immediately, and sparse oversized sources are rejected at admission.
    const auto pressureRoot = root / L"Backpressure";
    fs::create_directories(pressureRoot / L"Assets");
    const auto pressureBlocker = pressureRoot / L"Assets" / L"blocker.wav";
    WriteWave(pressureBlocker);
    auto pressureBackend = std::make_unique<GatedBackend>();
    auto* pressureControl = pressureBackend.get();
    GPlatform::Project::MediaProcessingService pressureService(std::move(pressureBackend));
    Require(pressureService.Start(pressureRoot, fs::path(L"Assets"), 1));
    const auto pressureBlockerId = pressureService.Enqueue(
        makeRecord(pressureBlocker, "pressure-blocker"));
    Require(pressureBlockerId != 0);
    pressureControl->WaitForFirstJob();
    std::vector<std::uint64_t> pressureIds;
    pressureIds.reserve(GPlatform::Project::MediaProcessingService::MaxQueuedJobs);
    for (std::size_t i = 0; i < GPlatform::Project::MediaProcessingService::MaxQueuedJobs; ++i)
    {
        const auto path = pressureRoot / L"Assets" / (L"queued-" + std::to_wstring(i) + L".wav");
        fs::copy_file(pressureBlocker, path, fs::copy_options::overwrite_existing);
        const auto id = pressureService.Enqueue(makeRecord(path, "pressure-" + std::to_string(i)));
        Require(id != 0);
        pressureIds.push_back(id);
    }
    const auto overflowPath = pressureRoot / L"Assets" / L"overflow.wav";
    fs::copy_file(pressureBlocker, overflowPath, fs::copy_options::overwrite_existing);
    Require(pressureService.Enqueue(makeRecord(overflowPath, "pressure-overflow")) == 0);
    Require(pressureService.PendingCount() == GPlatform::Project::MediaProcessingService::MaxQueuedJobs);
    Require(pressureService.Cancel(pressureIds.front()));
    Require(pressureService.PendingCount() + 1 ==
        GPlatform::Project::MediaProcessingService::MaxQueuedJobs);
    const auto admittedAfterCancel = pressureService.Enqueue(
        makeRecord(overflowPath, "pressure-after-cancel"));
    Require(admittedAfterCancel != 0);
    Require(pressureService.Cancel(admittedAfterCancel));
    for (const auto id : pressureIds) (void)pressureService.Cancel(id);
    Require(pressureService.PendingCount() == 0);
    Require(pressureService.Cancel(pressureBlockerId));
    GPlatform::Project::MediaProcessingSnapshot pressureCancelled{};
    const auto pressureDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do
    {
        Require(pressureService.GetSnapshot(pressureBlockerId, pressureCancelled));
        if (pressureCancelled.state == GPlatform::Project::MediaJobState::Cancelled) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < pressureDeadline);
    Require(pressureCancelled.state == GPlatform::Project::MediaJobState::Cancelled);

    const auto oversizedPath = pressureRoot / L"Assets" / L"oversized.wav";
    { std::ofstream oversized(oversizedPath, std::ios::binary); Require(static_cast<bool>(oversized)); }
    fs::resize_file(oversizedPath,
        GPlatform::Project::MediaProcessingService::MaxSourceFileBytes + 1);
    Require(pressureService.Enqueue(makeRecord(oversizedPath, "oversized-source")) == 0);
    pressureService.Shutdown();

    // Retry policy: transient hash failures are retried twice, then succeed on attempt three.
    const auto retryRoot = root / L"Retry";
    fs::create_directories(retryRoot / L"Assets");
    const auto retryWave = retryRoot / L"Assets" / L"retry.wav";
    WriteWave(retryWave);
    GPlatform::Project::MediaProcessingService retryService(std::make_unique<RetryBackend>());
    Require(retryService.Start(retryRoot, fs::path(L"Assets"), 1));
    const auto retryStarted = std::chrono::steady_clock::now();
    const auto retryId = retryService.Enqueue(makeRecord(retryWave, "retry-asset"));
    Require(retryId != 0);
    const auto retryDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        Require(retryService.GetSnapshot(retryId, snapshot));
        if (snapshot.state == GPlatform::Project::MediaJobState::Completed ||
            snapshot.state == GPlatform::Project::MediaJobState::Failed) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < retryDeadline);
    Require(snapshot.state == GPlatform::Project::MediaJobState::Completed);
    Require(snapshot.attemptCount == 3);
    Require(std::chrono::steady_clock::now() - retryStarted >= std::chrono::milliseconds(700));
    retryService.Shutdown();

    // Persistence: graceful shutdown preserves queued work, and a fresh service restores
    // the original job IDs, priority and asset paths before processing them.
    const auto persistenceRoot = root / L"Persistence";
    fs::create_directories(persistenceRoot / L"Assets");
    std::vector<GPlatform::Project::AssetRecord> persistedAssets;
    for (unsigned i = 0; i < 24; ++i)
    {
        const auto file = persistenceRoot / L"Assets" / (L"persist-" + std::to_wstring(i) + L".wav");
        WriteWave(file);
        persistedAssets.push_back(makeRecord(file, "persist-" + std::to_string(i)));
    }
    std::uint64_t cancelledPersistedId = 0, firstPersistedId = 0;
    auto persistenceBackend = std::make_unique<GatedBackend>();
    auto* persistenceGate = persistenceBackend.get();
    GPlatform::Project::MediaProcessingService beforeRestart(std::move(persistenceBackend));
    Require(beforeRestart.Start(persistenceRoot, fs::path(L"Assets"), 1));
    for (std::size_t i = 0; i < persistedAssets.size(); ++i)
    {
        const auto priority = i % 3 == 0 ? GPlatform::Project::MediaJobPriority::High :
            GPlatform::Project::MediaJobPriority::Normal;
        const auto id = beforeRestart.Enqueue(persistedAssets[i], priority);
        Require(id != 0);
        if (i == 0) { firstPersistedId = id; persistenceGate->WaitForFirstJob(); }
        if (i + 1 == persistedAssets.size()) cancelledPersistedId = id;
    }
    Require(cancelledPersistedId != 0 && firstPersistedId != 0 &&
        beforeRestart.Cancel(cancelledPersistedId));

    // Snapshot the journal while the first task is Running, then replay that exact
    // crash image in a second project copy. Running entries must recover as schedulable jobs.
    const auto crashRecoveryRoot = root / L"CrashRecovery";
    fs::create_directories(crashRecoveryRoot / L"Assets");
    for (const auto& record : persistedAssets)
        fs::copy_file(persistenceRoot / record.relativePath,
            crashRecoveryRoot / record.relativePath, fs::copy_options::overwrite_existing);
    fs::copy_file(persistenceRoot / L".gplatform-media-jobs.bin",
        crashRecoveryRoot / L".gplatform-media-jobs.bin", fs::copy_options::overwrite_existing);
    auto recoveryBackend = std::make_unique<GatedBackend>();
    auto* recoveryGate = recoveryBackend.get();
    GPlatform::Project::MediaProcessingService crashRecovery(std::move(recoveryBackend));
    Require(crashRecovery.Start(crashRecoveryRoot, fs::path(L"Assets"), 2));
    recoveryGate->WaitForFirstJob();
    GPlatform::Project::MediaProcessingSnapshot crashRestored{};
    Require(crashRecovery.GetSnapshot(firstPersistedId, crashRestored));
    Require(crashRestored.state == GPlatform::Project::MediaJobState::Queued ||
        crashRestored.state == GPlatform::Project::MediaJobState::Running);
    Require(crashRestored.attemptCount >= 1);
    recoveryGate->Release();
    crashRecovery.Shutdown();

    std::thread stopPersistence([&beforeRestart] { beforeRestart.Shutdown(); });
    const auto stoppingDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (beforeRestart.IsRunning() && std::chrono::steady_clock::now() < stoppingDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Require(!beforeRestart.IsRunning());
    persistenceGate->Release();
    stopPersistence.join();
    std::vector<std::uint64_t> queuedIds;
    for (const auto& item : beforeRestart.GetSnapshots())
        if (item.state == GPlatform::Project::MediaJobState::Queued) queuedIds.push_back(item.jobId);
    Require(!queuedIds.empty());
    Require(fs::is_regular_file(persistenceRoot / L".gplatform-media-jobs.bin"));
    GPlatform::Project::MediaProcessingService afterRestart;
    Require(afterRestart.Start(persistenceRoot, fs::path(L"Assets"), 2));
    for (const auto id : queuedIds)
    {
        GPlatform::Project::MediaProcessingSnapshot restored{};
        Require(afterRestart.GetSnapshot(id, restored));
        Require(restored.state != GPlatform::Project::MediaJobState::Failed &&
            restored.state != GPlatform::Project::MediaJobState::Cancelled);
        GPlatform::Project::MediaProcessingSnapshot original{};
        Require(beforeRestart.GetSnapshot(id, original));
        Require(restored.priority == original.priority);
        Require(restored.attemptCount >= original.attemptCount);
    }
    GPlatform::Project::MediaProcessingSnapshot cancelledSnapshot{};
    Require(!afterRestart.GetSnapshot(cancelledPersistedId, cancelledSnapshot));
    const auto restoreDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    for (;;)
    {
        bool allDone = true;
        for (const auto id : queuedIds)
        {
            GPlatform::Project::MediaProcessingSnapshot restored{};
            Require(afterRestart.GetSnapshot(id, restored));
            if (restored.state != GPlatform::Project::MediaJobState::Completed &&
                restored.state != GPlatform::Project::MediaJobState::Failed &&
                restored.state != GPlatform::Project::MediaJobState::Cancelled) allDone = false;
        }
        if (allDone) break;
        Require(std::chrono::steady_clock::now() < restoreDeadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    afterRestart.Shutdown();

    // Queue pressure, cancellation races, traversal rejection, and malformed-media handling.
    const auto stressRoot = root / L"Stress";
    fs::create_directories(stressRoot / L"Assets");
    std::vector<GPlatform::Project::AssetRecord> stressAssets;
    for (unsigned i = 0; i < 40; ++i)
    {
        const auto file = stressRoot / L"Assets" / (L"stress-" + std::to_wstring(i) + L".wav");
        WriteWave(file);
        stressAssets.push_back(makeRecord(file, "stress-" + std::to_string(i)));
    }
    GPlatform::Project::MediaProcessingService stressService;
    Require(stressService.Start(stressRoot, fs::path(L"Assets"), 4));
    std::vector<std::uint64_t> stressIds;
    std::mutex stressIdsMutex;
    std::atomic_bool producersSucceeded{true};
    std::vector<std::thread> producers;
    for (unsigned producer = 0; producer < 4; ++producer)
    {
        producers.emplace_back([&, producer]
        {
            for (unsigned index = producer * 10; index < (producer + 1) * 10; ++index)
            {
                const auto id = stressService.Enqueue(stressAssets[index],
                    GPlatform::Project::MediaJobPriority::Normal);
                if (!id) { producersSucceeded.store(false); continue; }
                std::scoped_lock lock(stressIdsMutex);
                stressIds.push_back(id);
            }
        });
    }
    for (auto& producer : producers) producer.join();
    Require(producersSucceeded.load() && stressIds.size() == stressAssets.size());
    GPlatform::Project::AssetRecord traversal = stressAssets.front();
    traversal.id = "traversal-attack";
    traversal.relativePath = fs::path(L"..") / L"outside.wav";
    Require(stressService.Enqueue(traversal) == 0);
    const auto outsideFile = root / L"outside.wav";
    WriteWave(outsideFile);
    const auto symlinkFile = stressRoot / L"Assets" / L"outside-link.wav";
    fs::create_symlink(outsideFile, symlinkFile, error);
    if (!error)
    {
        auto symlinkRecord = makeRecord(symlinkFile, "symlink-attack");
        Require(stressService.Enqueue(symlinkRecord) == 0);
    }
    error.clear();
    for (std::size_t i = 0; i < stressIds.size(); ++i)
        if ((i % 2) == 0) (void)stressService.Cancel(stressIds[i]);
    const auto stressDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    for (;;)
    {
        bool allTerminal = true;
        for (const auto id : stressIds)
        {
            GPlatform::Project::MediaProcessingSnapshot item{};
            Require(stressService.GetSnapshot(id, item));
            if (item.state != GPlatform::Project::MediaJobState::Completed &&
                item.state != GPlatform::Project::MediaJobState::Failed &&
                item.state != GPlatform::Project::MediaJobState::Cancelled) allTerminal = false;
        }
        if (allTerminal) break;
        Require(std::chrono::steady_clock::now() < stressDeadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    stressService.Shutdown();

    // Truncated and malformed media containers must fail closed without publishing artifacts.
    GPlatform::Project::MediaProcessingService malformedService;
    Require(malformedService.Start(stressRoot, fs::path(L"Assets"), 2));
    const auto malformedAudio = stressRoot / L"Assets" / L"malformed.wav";
    { std::ofstream bad(malformedAudio, std::ios::binary); bad.write("RIFF", 4); bad.write("BAD!", 4); }
    auto malformedAudioRecord = makeRecord(malformedAudio, "malformed-audio");
    const auto malformedAudioId = malformedService.Enqueue(malformedAudioRecord);
    Require(malformedAudioId != 0);
    const auto malformedVideo = stressRoot / L"Assets" / L"malformed.avi";
    { std::ofstream bad(malformedVideo, std::ios::binary); bad << "not-an-avi-container"; }
    auto malformedVideoRecord = makeRecord(malformedVideo, "malformed-video");
    malformedVideoRecord.type = GPlatform::Project::AssetType::Video;
    const auto malformedVideoId = malformedService.Enqueue(malformedVideoRecord);
    Require(malformedVideoId != 0);
    const auto malformedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    for (;;)
    {
        GPlatform::Project::MediaProcessingSnapshot audioResult{}, videoResult{};
        Require(malformedService.GetSnapshot(malformedAudioId, audioResult) &&
            malformedService.GetSnapshot(malformedVideoId, videoResult));
        const auto terminal = [](GPlatform::Project::MediaJobState state)
        {
            return state == GPlatform::Project::MediaJobState::Completed ||
                state == GPlatform::Project::MediaJobState::Failed ||
                state == GPlatform::Project::MediaJobState::Cancelled;
        };
        if (terminal(audioResult.state) && terminal(videoResult.state))
        {
            Require(audioResult.state == GPlatform::Project::MediaJobState::Completed);
            Require(videoResult.state == GPlatform::Project::MediaJobState::Completed);
            Require(audioResult.attemptCount == 1 && videoResult.attemptCount == 1);
            Require(audioResult.waveformPath.empty());
            Require(videoResult.thumbnailPath.empty());
            Require(!audioResult.warnings.empty());
            Require(!videoResult.warnings.empty());
            break;
        }
        Require(std::chrono::steady_clock::now() < malformedDeadline);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    malformedService.Shutdown();

        // A corrupt persistent journal must fail closed instead of trusting partial records.
    const auto corruptRoot = root / L"CorruptJournal";
    fs::create_directories(corruptRoot / L"Assets");
    { std::ofstream corrupt(corruptRoot / L".gplatform-media-jobs.bin", std::ios::binary); corrupt << "not-a-job-journal"; }
    GPlatform::Project::MediaProcessingService corruptService;
    Require(!corruptService.Start(corruptRoot, fs::path(L"Assets"), 1));

    service.Shutdown();
    fs::remove_all(root, error);
    return 0;
}
