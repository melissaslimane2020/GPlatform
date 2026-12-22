#include "GPlatform/Audio/AudioQualityDiagnostics.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <limits>

using GPlatform::Audio::AudioQualityDiagnostics;

int main() {
    AudioQualityDiagnostics diagnostics;
    std::array<float, 4> firstBlock{0.0f, 0.0f, 0.9f, -0.9f};
    diagnostics.ProcessBlock(firstBlock.data(), 2, 2);
    auto stats = diagnostics.GetStats();
    assert(stats.analyzedSamples == 4 && stats.analyzedBlocks == 1);
    assert(stats.clickCandidates == 2 && stats.clippedSamples == 0);
    assert(std::abs(stats.maximumSamplePeak - 0.9f) < 1.0e-6f);
    assert(std::abs(stats.rmsLevel - std::sqrt(0.405f)) < 1.0e-5f);

    std::array<float, 2> boundaryBlock{0.0f, 1.0f};
    diagnostics.ProcessBlock(boundaryBlock.data(), 1, 2);
    stats = diagnostics.GetStats();
    assert(stats.analyzedSamples == 6 && stats.analyzedBlocks == 2);
    assert(stats.clickCandidates >= 3 && stats.boundaryDiscontinuities >= 1);
    assert(stats.clippedSamples == 1 && stats.maximumSamplePeak == 1.0f);

    std::array<float, 3> invalidBlock{
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(), -0.25f
    };
    diagnostics.ProcessBlock(invalidBlock.data(), 3, 1);
    stats = diagnostics.GetStats();
    assert(stats.nonFiniteSamples == 2);
    assert(invalidBlock[0] == 0.0f && invalidBlock[1] == 0.0f);
    assert(stats.analyzedSamples == 9);

    AudioQualityDiagnostics stutter;
    for (std::uint64_t i = 0; i < 1000; ++i)
        stutter.RecordCallbackTiming(i < 990 ? 1000000u : 12000000u, 10000000u);
    stutter.RecordUnderrun(128);
    stutter.RecordOverrun(64);
    const auto stutterStats = stutter.GetStutterStats();
    assert(stutterStats.callbacks == 1000);
    assert(stutterStats.deadlineMisses == 10);
    assert(stutterStats.underrunEvents == 1 && stutterStats.underrunFrames == 128);
    assert(stutterStats.overrunEvents == 1 && stutterStats.overrunFrames == 64);
    assert(stutterStats.p50UtilizationPermille == 100);
    assert(stutterStats.p95UtilizationPermille == 100);
    assert(stutterStats.p99UtilizationPermille == 100);
    assert(stutterStats.p999UtilizationPermille == 1001);
    assert(stutterStats.p99UtilizationPermille >= stutterStats.p95UtilizationPermille);
    assert(stutterStats.p999UtilizationPermille >= stutterStats.p99UtilizationPermille);
    assert(!stutterStats.withinBudget);

    stutter.ResetStutterStats();
    const auto resetStutterStats = stutter.GetStutterStats();
    assert(resetStutterStats.callbacks == 0 && resetStutterStats.deadlineMisses == 0);
    assert(resetStutterStats.underrunEvents == 0 && resetStutterStats.overrunEvents == 0);

    AudioQualityDiagnostics silence;
    std::array<float, 8> zeros{};
    silence.ProcessBlock(zeros.data(), 4, 2);
    const auto silenceStats = silence.GetStats();
    assert(silenceStats.silentBlocks == 1);
    assert(silenceStats.peakLevel == 0.0f && silenceStats.rmsLevel == 0.0f);
    return 0;
}
