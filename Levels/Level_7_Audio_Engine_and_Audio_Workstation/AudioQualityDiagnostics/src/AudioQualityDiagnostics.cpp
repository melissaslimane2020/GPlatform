#include "GPlatform/Audio/AudioQualityDiagnostics.hpp"
#include <algorithm>
#include <limits>
#include <cmath>
#include <algorithm>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace GPlatform::Audio {


AudioPlatformClass CurrentAudioPlatformClass() noexcept {
#if defined(_WIN32)
    return AudioPlatformClass::WindowsDesktop;
#elif defined(__ANDROID__)
    return AudioPlatformClass::Android;
#elif defined(__APPLE__)
    #if TARGET_OS_IPHONE
        return AudioPlatformClass::IOS;
    #else
        return AudioPlatformClass::AppleDesktop;
    #endif
#elif defined(__EMSCRIPTEN__)
    return AudioPlatformClass::Web;
#elif defined(__linux__)
    return AudioPlatformClass::LinuxDesktop;
#else
    return AudioPlatformClass::Unknown;
#endif
}

namespace {
AudioStutterBudget BudgetFor(AudioPlatformClass platform) noexcept {
    switch (platform) {
    case AudioPlatformClass::WindowsDesktop:
    case AudioPlatformClass::AppleDesktop:
    case AudioPlatformClass::LinuxDesktop: return {500, 750, 900, 0, 0, 0};
    case AudioPlatformClass::Android:
    case AudioPlatformClass::IOS: return {400, 600, 800, 0, 0, 0};
    case AudioPlatformClass::Web:
    case AudioPlatformClass::Unknown: return {350, 550, 750, 0, 0, 0};
    }
    return {350, 550, 750, 0, 0, 0};
}

std::uint16_t PercentileUpperBound(
    const std::array<std::atomic<std::uint64_t>, 1002>& histogram,
    std::uint64_t count, std::uint32_t percentile) noexcept {
    if (count == 0) return 0;
    const std::uint64_t rank = (count * percentile + 999u) / 1000u;
    std::uint64_t cumulative = 0;
    for (std::size_t i = 0; i < histogram.size(); ++i) {
        cumulative += histogram[i].load(std::memory_order_relaxed);
        if (cumulative >= rank) {
            return static_cast<std::uint16_t>(i);
        }
    }
    return 65535;
}
} // namespace

void AudioQualityDiagnostics::RecordCallbackTiming(
    std::uint64_t elapsedNanoseconds, std::uint64_t deadlineNanoseconds) noexcept {
    if (deadlineNanoseconds == 0) return;
    const std::uint64_t utilization = elapsedNanoseconds > (std::numeric_limits<std::uint64_t>::max)() / 1000u
        ? 65535u : (elapsedNanoseconds * 1000u) / deadlineNanoseconds;
    const std::size_t bucket = static_cast<std::size_t>((std::min<std::uint64_t>)(utilization, 1001u));
    m_utilizationHistogram[bucket].fetch_add(1, std::memory_order_relaxed);
    m_timedCallbacks.fetch_add(1, std::memory_order_relaxed);
    if (elapsedNanoseconds > deadlineNanoseconds)
        m_deadlineMisses.fetch_add(1, std::memory_order_relaxed);
}

void AudioQualityDiagnostics::RecordUnderrun(std::uint64_t missingFrames) noexcept {
    m_underrunEvents.fetch_add(1, std::memory_order_relaxed);
    m_underrunFrames.fetch_add(missingFrames, std::memory_order_relaxed);
}

void AudioQualityDiagnostics::RecordOverrun(std::uint64_t droppedFrames) noexcept {
    m_overrunEvents.fetch_add(1, std::memory_order_relaxed);
    m_overrunFrames.fetch_add(droppedFrames, std::memory_order_relaxed);
}


void AudioQualityDiagnostics::ResetStutterStats() noexcept {
    for (auto& bucket : m_utilizationHistogram) bucket.store(0, std::memory_order_relaxed);
    m_timedCallbacks.store(0, std::memory_order_relaxed);
    m_deadlineMisses.store(0, std::memory_order_relaxed);
    m_underrunEvents.store(0, std::memory_order_relaxed);
    m_underrunFrames.store(0, std::memory_order_relaxed);
    m_overrunEvents.store(0, std::memory_order_relaxed);
    m_overrunFrames.store(0, std::memory_order_relaxed);
}

AudioStutterStats AudioQualityDiagnostics::GetStutterStats() const noexcept {
    AudioStutterStats stats{};
    stats.platform = CurrentAudioPlatformClass();
    // Derive the sample count from the same histogram snapshot used for quantiles;
    // this avoids a transient count/histogram mismatch during concurrent callbacks.
    for (const auto& bucket : m_utilizationHistogram)
        stats.callbacks += bucket.load(std::memory_order_relaxed);
    stats.deadlineMisses = m_deadlineMisses.load(std::memory_order_relaxed);
    stats.underrunEvents = m_underrunEvents.load(std::memory_order_relaxed);
    stats.underrunFrames = m_underrunFrames.load(std::memory_order_relaxed);
    stats.overrunEvents = m_overrunEvents.load(std::memory_order_relaxed);
    stats.overrunFrames = m_overrunFrames.load(std::memory_order_relaxed);
    stats.budget = BudgetFor(stats.platform);
    stats.deadlineMissRatePermille = stats.callbacks == 0 ? 0 :
        static_cast<std::uint32_t>((stats.deadlineMisses * 1000u) / stats.callbacks);
    stats.p50UtilizationPermille = PercentileUpperBound(m_utilizationHistogram, stats.callbacks, 500);
    stats.p95UtilizationPermille = PercentileUpperBound(m_utilizationHistogram, stats.callbacks, 950);
    stats.p99UtilizationPermille = PercentileUpperBound(m_utilizationHistogram, stats.callbacks, 990);
    stats.p999UtilizationPermille = PercentileUpperBound(m_utilizationHistogram, stats.callbacks, 999);
    stats.withinBudget = stats.callbacks != 0 &&
        stats.p95UtilizationPermille <= stats.budget.p95UtilizationPermille &&
        stats.p99UtilizationPermille <= stats.budget.p99UtilizationPermille &&
        stats.p999UtilizationPermille <= stats.budget.p999UtilizationPermille &&
        stats.deadlineMissRatePermille <= stats.budget.maximumDeadlineMissPermille &&
        stats.underrunEvents <= stats.budget.maximumUnderrunEvents &&
        stats.overrunEvents <= stats.budget.maximumOverrunEvents;
    return stats;
}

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
