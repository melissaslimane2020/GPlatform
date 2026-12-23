#pragma once

// VoiceManagement-owned unit coverage for deterministic voice policy and
// frame-clock contracts. These tests intentionally avoid opening an audio device.
#include "GPlatform/Audio/AudioClock.hpp"
#include "GPlatform/Audio/AudioFrameQuantization.hpp"
#include "GPlatform/Audio/AudioVoicePriorityPolicy.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

namespace {

using namespace GPlatform::Audio;
using namespace GPlatform::Audio::Detail;

void TestVoiceStealOrderingIsDeterministic()
{
    const AudioVoiceStealCandidate lowerPriority{0.2f, 1.0f, 100, 9};
    const AudioVoiceStealCandidate quieter{0.5f, 0.1f, 200, 8};
    const AudioVoiceStealCandidate louder{0.5f, 0.8f, 100, 1};
    const AudioVoiceStealCandidate older{0.5f, 0.1f, 100, 9};
    const AudioVoiceStealCandidate newer{0.5f, 0.1f, 200, 1};
    const AudioVoiceStealCandidate lowerIdentity{0.5f, 0.1f, 100, 2};

    assert(IsBetterVoiceStealVictim(lowerPriority, quieter));
    assert(IsBetterVoiceStealVictim(quieter, louder));
    assert(IsBetterVoiceStealVictim(older, newer));
    assert(IsBetterVoiceStealVictim(lowerIdentity, older));
    assert(!IsBetterVoiceStealVictim(older, lowerIdentity));
}

void TestIncomingPriorityMustBeStrictlyHigher()
{
    assert(CanStealForIncomingPriority(0.6f, 0.5f));
    assert(!CanStealForIncomingPriority(0.5f, 0.5f));
    assert(!CanStealForIncomingPriority(0.4f, 0.5f));
    assert(!CanStealForIncomingPriority(
        std::numeric_limits<float>::quiet_NaN(), 0.5f));
    assert(!CanStealForIncomingPriority(
        std::numeric_limits<float>::infinity(), 0.5f));
}

void TestAudibilityFailsClosedAndClamps()
{
    assert(CalculateVoiceAudibility(1.0f, 0.5f, 0.5f, 0.8f, 1.0f, 0.5f, false)
        == 0.1f);
    assert(CalculateVoiceAudibility(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, true)
        == 0.0f);
    assert(CalculateVoiceAudibility(2.0f, 2.0f, 2.0f, 1.0f, 1.0f, 1.0f, false)
        == 4.0f);
    assert(CalculateVoiceAudibility(-1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false)
        == 0.0f);
    assert(CalculateVoiceAudibility(
        std::numeric_limits<float>::quiet_NaN(), 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, false)
        == 0.0f);
}

void TestFrameClockMonotonicityAndExhaustion()
{
    AudioFrameClock clock;
    std::uint64_t first = 99;
    assert(clock.TryAdvance(0, first) && first == 0);
    assert(clock.TryAdvance(128, first) && first == 0);
    assert(clock.TryAdvance(64, first) && first == 128);

    std::uint64_t position = 0;
    assert(clock.TryGetPosition(position) && position == 192);
    assert(clock.TryAdvance(AudioFrameClock::MaxPosition - position, first));
    assert(first == 192);
    assert(!clock.TryAdvance(1, first));
    assert(clock.IsExhausted());
    assert(!clock.TryGetPosition(position));
    assert(clock.GetPositionOrExhausted() == AudioFrameClock::ExhaustedValue);

    clock.Reset();
    assert(!clock.IsExhausted());
    assert(clock.TryGetPosition(position) && position == 0);
}

void TestFrameClockConcurrentAdvancesAreLossless()
{
    AudioFrameClock clock;
    constexpr std::size_t threadCount = 8;
    constexpr std::uint64_t advancesPerThread = 4000;
    std::array<std::thread, threadCount> workers;

    for (auto& worker : workers) {
        worker = std::thread([&clock] {
            for (std::uint64_t i = 0; i < advancesPerThread; ++i) {
                std::uint64_t firstFrame = 0;
                const bool advanced = clock.TryAdvance(1, firstFrame);
                assert(advanced);
            }
        });
    }
    for (auto& worker : workers) worker.join();

    std::uint64_t position = 0;
    assert(clock.TryGetPosition(position));
    assert(position == threadCount * advancesPerThread);
}

void TestFrameQuantizationBoundariesAndOverflow()
{
    std::uint64_t frame = 0;
    assert(AudioTimeToFrame(1, 2, 10, frame, AudioFrameRounding::Floor) && frame == 5);
    assert(AudioTimeToFrame(1, 4, 10, frame, AudioFrameRounding::NearestTiesUp) && frame == 3);
    assert(AudioTimeToFrame(1, 4, 10, frame, AudioFrameRounding::Ceil) && frame == 3);
    assert(!AudioTimeToFrame(1, 0, 10, frame));

    std::uint64_t snapped = 0;
    assert(SnapAudioFrame(15, 10, snapped) && snapped == 20);
    assert(SnapAudioFrame(14, 10, snapped) && snapped == 10);
    assert(!SnapAudioFrame(10, 0, snapped));
    assert(IsValidAudioFrameRange(10, 11));
    assert(!IsValidAudioFrameRange(11, 11));
    assert(!IsValidAudioFrameRange(12, 11));

    assert(!AudioTimeToFrame(std::numeric_limits<std::uint64_t>::max(),
        1, std::numeric_limits<std::uint32_t>::max(), frame));
}

} // namespace

int main()
{
    TestVoiceStealOrderingIsDeterministic();
    TestIncomingPriorityMustBeStrictlyHigher();
    TestAudibilityFailsClosedAndClamps();
    TestFrameClockMonotonicityAndExhaustion();
    TestFrameClockConcurrentAdvancesAreLossless();
    TestFrameQuantizationBoundariesAndOverflow();
    return 0;
}
