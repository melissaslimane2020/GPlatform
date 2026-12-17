#include "GPlatform/Project/MediaProcessingService.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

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

    service.Shutdown();
    fs::remove_all(root, error);
    return 0;
}
