#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace GPlatform::Audio {

static_assert(std::atomic<float>::is_always_lock_free,
    "Audio callback diagnostics require lock-free float atomics.");
static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
    "Audio callback diagnostics require lock-free 64-bit atomics.");

enum class AudioPlatformClass : std::uint8_t { WindowsDesktop, AppleDesktop, LinuxDesktop, Android, IOS, Web, Unknown };
[[nodiscard]] AudioPlatformClass CurrentAudioPlatformClass() noexcept;
struct AudioStutterBudget { std::uint16_t p95UtilizationPermille=500, p99UtilizationPermille=750, p999UtilizationPermille=900; std::uint32_t maximumDeadlineMissPermille=0; std::uint64_t maximumUnderrunEvents=0, maximumOverrunEvents=0; };
struct AudioStutterStats { AudioPlatformClass platform=AudioPlatformClass::Unknown; std::uint64_t callbacks=0, deadlineMisses=0, underrunEvents=0, underrunFrames=0, overrunEvents=0, overrunFrames=0; std::uint16_t p50UtilizationPermille=0, p95UtilizationPermille=0, p99UtilizationPermille=0, p999UtilizationPermille=0; std::uint32_t deadlineMissRatePermille=0; AudioStutterBudget budget{}; bool withinBudget=false; };
struct AudioQualityDiagnosticsStats {
    std::uint64_t analyzedSamples = 0;
    std::uint64_t analyzedBlocks = 0;
    std::uint64_t clickCandidates = 0;
    std::uint64_t clippedSamples = 0;
    std::uint64_t nonFiniteSamples = 0;
    std::uint64_t silentBlocks = 0;
    std::uint64_t boundaryDiscontinuities = 0;
    float maximumSamplePeak = 0.0f;
    float maximumAdjacentDelta = 0.0f;
    float peakLevel = 0.0f;
    float rmsLevel = 0.0f;
    float clickThreshold = 0.8f;
    float clippingThreshold = 0.999f;
};

class AudioQualityDiagnostics final {
public:
    static constexpr std::size_t MaxTrackedChannels = 32;
    void ProcessBlock(float* interleavedSamples, std::size_t frameCount,
        std::size_t channels) noexcept;
    [[nodiscard]] AudioQualityDiagnosticsStats GetStats() const noexcept;
    void RecordCallbackTiming(std::uint64_t elapsedNanoseconds, std::uint64_t deadlineNanoseconds) noexcept;
    void RecordUnderrun(std::uint64_t missingFrames) noexcept;
    void RecordOverrun(std::uint64_t droppedFrames) noexcept;
    [[nodiscard]] AudioStutterStats GetStutterStats() const noexcept;
    void ResetStutterStats() noexcept;

private:
    static void UpdateMaximum(std::atomic<float>& target, float value) noexcept;
    std::atomic<std::uint64_t> m_analyzedSamples{0};
    std::atomic<std::uint64_t> m_analyzedBlocks{0};
    std::atomic<std::uint64_t> m_clickCandidates{0};
    std::atomic<std::uint64_t> m_clippedSamples{0};
    std::atomic<std::uint64_t> m_nonFiniteSamples{0};
    std::atomic<std::uint64_t> m_silentBlocks{0};
    std::atomic<std::uint64_t> m_boundaryDiscontinuities{0};
    std::atomic<float> m_maximumSamplePeak{0.0f};
    std::atomic<float> m_maximumAdjacentDelta{0.0f};
    std::atomic<float> m_peakLevel{0.0f};
    std::atomic<float> m_rmsLevel{0.0f};
    std::array<std::atomic<std::uint64_t>, 1002> m_utilizationHistogram{};
    std::atomic<std::uint64_t> m_timedCallbacks{0}, m_deadlineMisses{0};
    std::atomic<std::uint64_t> m_underrunEvents{0}, m_underrunFrames{0}, m_overrunEvents{0}, m_overrunFrames{0};
    std::array<float, MaxTrackedChannels> m_previousFrame{};
    bool m_hasPreviousFrame = false;
};

} // namespace GPlatform::Audio
