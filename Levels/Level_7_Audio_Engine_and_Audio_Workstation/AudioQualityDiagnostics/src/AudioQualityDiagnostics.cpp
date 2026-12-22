#include "GPlatform/Audio/AudioQualityDiagnostics.hpp"
#include <algorithm>
#include <cmath>

namespace GPlatform::Audio {

void AudioQualityDiagnostics::UpdateMaximum(std::atomic<float>& target, float value) noexcept {
    float current = target.load(std::memory_order_relaxed);
    // Diagnostics are best-effort on the real-time path. A single strong CAS
    // keeps contention from turning a metrics update into an unbounded retry.
    if (value > current) {
        (void)target.compare_exchange_strong(
            current, value, std::memory_order_relaxed, std::memory_order_relaxed);
    }
}

void AudioQualityDiagnostics::ProcessBlock(float* samples, std::size_t frameCount,
    std::size_t channels) noexcept {
    if (samples == nullptr || frameCount == 0 || channels == 0) return;
    constexpr float clickThreshold = 0.8f;
    constexpr float clippingThreshold = 0.999f;
    float blockPeak = 0.0f;
    float blockMaximumDelta = 0.0f;
    double squareSum = 0.0;
    std::uint64_t clickCandidates = 0, clippedSamples = 0, nonFiniteSamples = 0;
    std::uint64_t boundaryDiscontinuities = 0;
    bool silent = true;

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        for (std::size_t channel = 0; channel < channels; ++channel) {
            const std::size_t index = frame * channels + channel;
            float value = samples[index];
            if (!std::isfinite(value)) {
                ++nonFiniteSamples;
                value = 0.0f;
                samples[index] = 0.0f;
            }
            const float magnitude = std::abs(value);
            blockPeak = (std::max)(blockPeak, magnitude);
            squareSum += static_cast<double>(value) * static_cast<double>(value);
            if (magnitude >= clippingThreshold) ++clippedSamples;
            if (magnitude > 1.0e-5f) silent = false;

            if (channel < MaxTrackedChannels && m_hasPreviousFrame) {
                const float delta = std::abs(value - m_previousFrame[channel]);
                blockMaximumDelta = (std::max)(blockMaximumDelta, delta);
                if (delta >= clickThreshold) {
                    ++clickCandidates;
                    if (frame == 0) ++boundaryDiscontinuities;
                }
            }
            if (channel < MaxTrackedChannels) m_previousFrame[channel] = value;
        }
        m_hasPreviousFrame = true;
    }

    if (silent) m_silentBlocks.fetch_add(1, std::memory_order_relaxed);
    const auto sampleCount = static_cast<std::uint64_t>(frameCount) * static_cast<std::uint64_t>(channels);
    m_analyzedSamples.fetch_add(sampleCount, std::memory_order_relaxed);
    m_analyzedBlocks.fetch_add(1, std::memory_order_relaxed);
    m_clickCandidates.fetch_add(clickCandidates, std::memory_order_relaxed);
    m_clippedSamples.fetch_add(clippedSamples, std::memory_order_relaxed);
    m_nonFiniteSamples.fetch_add(nonFiniteSamples, std::memory_order_relaxed);
    m_boundaryDiscontinuities.fetch_add(boundaryDiscontinuities, std::memory_order_relaxed);
    UpdateMaximum(m_maximumSamplePeak, blockPeak);
    UpdateMaximum(m_maximumAdjacentDelta, blockMaximumDelta);
    m_peakLevel.store(blockPeak, std::memory_order_relaxed);
    m_rmsLevel.store(static_cast<float>(std::sqrt(squareSum / static_cast<double>(sampleCount))),
        std::memory_order_relaxed);
}

AudioQualityDiagnosticsStats AudioQualityDiagnostics::GetStats() const noexcept {
    AudioQualityDiagnosticsStats stats{};
    stats.analyzedSamples = m_analyzedSamples.load(std::memory_order_relaxed);
    stats.analyzedBlocks = m_analyzedBlocks.load(std::memory_order_relaxed);
    stats.clickCandidates = m_clickCandidates.load(std::memory_order_relaxed);
    stats.clippedSamples = m_clippedSamples.load(std::memory_order_relaxed);
    stats.nonFiniteSamples = m_nonFiniteSamples.load(std::memory_order_relaxed);
    stats.silentBlocks = m_silentBlocks.load(std::memory_order_relaxed);
    stats.boundaryDiscontinuities = m_boundaryDiscontinuities.load(std::memory_order_relaxed);
    stats.maximumSamplePeak = m_maximumSamplePeak.load(std::memory_order_relaxed);
    stats.maximumAdjacentDelta = m_maximumAdjacentDelta.load(std::memory_order_relaxed);
    stats.peakLevel = m_peakLevel.load(std::memory_order_relaxed);
    stats.rmsLevel = m_rmsLevel.load(std::memory_order_relaxed);
    return stats;
}

} // namespace GPlatform::Audio
