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
    std::array<float, MaxTrackedChannels> m_previousFrame{};
    bool m_hasPreviousFrame = false;
};

} // namespace GPlatform::Audio
