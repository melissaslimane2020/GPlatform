#include "GPlatform/Audio/TimelineAudioMixer.hpp"
#include "GPlatform/Audio/PitchPreservationEngine.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <atomic>
#include <thread>
#include <vector>

namespace Audio = GPlatform::Audio;
namespace Timeline = GPlatform::Timeline;

int main()
{
    // WSOLA must change duration without changing the dominant sine frequency.
    constexpr std::uint32_t pitchSampleRate = 48000;
    constexpr std::uint32_t pitchInputFrames = pitchSampleRate;
    constexpr double pitchTestFrequency = 997.0;
    std::vector<float> pitchInput(static_cast<std::size_t>(pitchInputFrames) * 2);
    for (std::uint32_t frame = 0; frame < pitchInputFrames; ++frame)
    {
        const float sample = 0.4f * static_cast<float>(
            std::sin(2.0 * 3.14159265358979323846 * pitchTestFrequency * frame / pitchSampleRate));
        pitchInput[frame * 2] = sample;
        pitchInput[frame * 2 + 1] = sample;
    }
    for (const double rate : {0.75, 1.5, 2.0})
    {
        std::vector<float> stretched;
        assert(Audio::PitchPreservationEngine::Process(pitchInput.data(), pitchInputFrames,
            2, pitchSampleRate, rate, stretched));
        const auto expectedFrames = static_cast<std::uint32_t>(std::llround(pitchInputFrames / rate));
        assert(stretched.size() == static_cast<std::size_t>(expectedFrames) * 2);
        std::uint32_t crossings = 0;
        for (std::uint32_t frame = 1; frame < expectedFrames; ++frame)
            if (stretched[(frame - 1) * 2] <= 0.0f && stretched[frame * 2] > 0.0f)
                ++crossings;
        const double measuredFrequency = static_cast<double>(crossings) * pitchSampleRate / expectedFrames;
        assert(std::abs(measuredFrequency - pitchTestFrequency) < 25.0);
        for (const float sample : stretched) assert(std::isfinite(sample));
    }
    // Exercise decoder-sized packets as well as long-form material; adaptive
    // WSOLA windows must retain the tone while producing the requested duration.
    constexpr std::uint32_t packetFrames = 1024;
    std::vector<float> packetInput(static_cast<std::size_t>(packetFrames) * 2);
    for (std::uint32_t frame = 0; frame < packetFrames; ++frame)
    {
        const float sample = 0.35f * static_cast<float>(
            std::sin(2.0 * 3.14159265358979323846 * pitchTestFrequency * frame / pitchSampleRate));
        packetInput[frame * 2] = sample;
        packetInput[frame * 2 + 1] = sample;
    }
    for (const double rate : {0.75, 1.5})
    {
        std::vector<float> stretched;
        assert(Audio::PitchPreservationEngine::Process(packetInput.data(), packetFrames,
            2, pitchSampleRate, rate, stretched));
        const auto frames = static_cast<std::uint32_t>(std::llround(packetFrames / rate));
        assert(stretched.size() == static_cast<std::size_t>(frames) * 2);
        std::uint32_t crossings = 0;
        for (std::uint32_t frame = 1; frame < frames; ++frame)
            if (stretched[(frame - 1) * 2] <= 0.0f && stretched[frame * 2] > 0.0f)
                ++crossings;
        const double measured = static_cast<double>(crossings) * pitchSampleRate / frames;
        assert(std::abs(measured - pitchTestFrequency) < 100.0);
    }
    // Advanced playback gain: master gain changes are ramped, while a
    // linked-channel peak limiter prevents summed sources from clipping.
    {
        GPlatform::Audio::TimelineAudioMixer gainMixer;
        const int gainSource = gainMixer.AcquireSource();
        assert(gainSource >= 0);
        std::array<float, 256> hotSignal{};
        hotSignal.fill(1.5f);
        assert(gainMixer.Submit(gainSource, 0, hotSignal.data(), 128,
            48000, 2, 1.0f, 0.0f));
        std::array<float, 256> limitedOutput{};
        gainMixer.Mix(limitedOutput.data(), 128, 48000, 0);
        for (const float sample : limitedOutput)
            assert(std::isfinite(sample) && std::abs(sample) <= 0.98001f);
        auto gainStats = gainMixer.GetGainControlStats();
        assert(gainStats.peakBeforeLimiter > 1.0f);
        assert(gainStats.peakAfterLimiter <= 0.98001f);
        assert(gainStats.limitedFrames > 0);
        assert(gainStats.limiterReductionDb > 0.0f);

        assert(gainMixer.SetMasterGainDb(-6.0f));
        assert(!gainMixer.SetMasterGainDb(13.0f));
        assert(!gainMixer.SetMasterGain(std::numeric_limits<float>::quiet_NaN()));
        assert(gainMixer.SetLimiterCeiling(1.0f));
        assert(!gainMixer.SetLimiterCeiling(1.1f));
        const auto nextPts = static_cast<GPlatform::Timeline::Tick>(
            (128ull * GPlatform::Timeline::TicksPerSecond) / 48000ull);
        assert(gainMixer.Submit(gainSource, nextPts, hotSignal.data(), 128,
            48000, 2, 1.0f, 0.0f));
        std::array<float, 256> rampedOutput{};
        gainMixer.Mix(rampedOutput.data(), 128, 48000, nextPts);
        assert(std::abs(rampedOutput.back()) < std::abs(rampedOutput.front()));
        assert(gainMixer.GetGainControlStats().appliedGain < 1.0f);
        gainMixer.SetLimiterEnabled(false);
        assert(gainMixer.SetMasterGain(1.0f));
        gainMixer.ReleaseSource(gainSource);
    }

    // Per-source volume/pan automation is ramped across decoder blocks,
    // rather than changing gain discontinuously at a block boundary.
    {
        GPlatform::Audio::TimelineAudioMixer sourceGainMixer;
        const int source = sourceGainMixer.AcquireSource();
        assert(source >= 0);
        std::array<float, 960> constantSignal{};
        constantSignal.fill(0.25f);
        assert(sourceGainMixer.Submit(source, 0, constantSignal.data(), 480,
            48000, 2, 1.0f, 0.0f));
        std::array<float, 960> initialOutput{};
        sourceGainMixer.Mix(initialOutput.data(), 480, 48000, 0);
        const auto boundary = static_cast<GPlatform::Timeline::Tick>(
            (480ull * GPlatform::Timeline::TicksPerSecond) / 48000ull);
        assert(sourceGainMixer.Submit(source, boundary, constantSignal.data(), 480,
            48000, 2, 0.0f, 0.0f));
        std::array<float, 256> fadedOutput{};
        sourceGainMixer.Mix(fadedOutput.data(), 128, 48000, boundary);
        assert(std::abs(fadedOutput.back()) > 0.0f);
        assert(std::abs(fadedOutput.back()) < std::abs(initialOutput.back()));
        sourceGainMixer.ReleaseSource(source);
    }

    using namespace GPlatform;
    Audio::TimelineAudioMixer mixer;
    const int left = mixer.AcquireSource();
    const int right = mixer.AcquireSource();
    assert(left >= 0 && right >= 0 && left != right);

    std::array<float, 480 * 2> leftSamples{};
    std::array<float, 480 * 2> rightSamples{};
    for (std::size_t i = 0; i < 480; ++i)
    {
        leftSamples[i * 2] = 0.25f;
        leftSamples[i * 2 + 1] = 0.25f;
        rightSamples[i * 2] = 0.5f;
        rightSamples[i * 2 + 1] = 0.5f;
    }
    assert(mixer.Submit(left, 0, leftSamples.data(), 480, 48000, 2, 1.0f, -1.0f));
    assert(mixer.Submit(right, 0, rightSamples.data(), 480, 48000, 2, 1.0f, 1.0f));

    std::array<float, 480 * 2> output{};
    mixer.Mix(output.data(), 480, 48000, 0);
    for (std::size_t i = 0; i < 480; ++i)
    {
        assert(std::abs(output[i * 2] - 0.25f) < 1.0e-5f);
        assert(std::abs(output[i * 2 + 1] - 0.5f) < 1.0e-5f);
    }

    std::array<float, 64 * 2> silence{};
    mixer.Mix(silence.data(), 64, 48000, 100000);
    for (const float sample : silence) assert(sample == 0.0f);

    // Signal-level regression: feed a known 1 kHz sine wave through the real
    // mixer and validate its measured sample count, RMS, peak and frequency.
    // Center pan uses equal-power gains, so each output channel is input * sqrt(0.5).
    Audio::TimelineAudioMixer signalMixer;
    const int signalSource = signalMixer.AcquireSource();
    assert(signalSource >= 0);
    constexpr std::uint32_t signalFrames = 480;
    constexpr std::uint32_t signalRate = 48000;
    constexpr double signalFrequency = 1000.0;
    constexpr float signalAmplitude = 0.5f;
    std::array<float, signalFrames * 2> sineInput{};
    for (std::uint32_t frame = 0; frame < signalFrames; ++frame)
    {
        const float sample = signalAmplitude * static_cast<float>(
            std::sin(2.0 * 3.14159265358979323846 * signalFrequency * frame / signalRate));
        sineInput[frame * 2] = sample;
        sineInput[frame * 2 + 1] = sample;
    }
    assert(signalMixer.Submit(signalSource, 0, sineInput.data(), signalFrames,
        signalRate, 2, 1.0f, 0.0f));
    std::array<float, signalFrames * 2> sineOutput{};
    signalMixer.Mix(sineOutput.data(), signalFrames, signalRate, 0);

    double leftSquareSum = 0.0;
    double rightSquareSum = 0.0;
    float leftPeak = 0.0f;
    float rightPeak = 0.0f;
    std::uint32_t positiveZeroCrossings = 0;
    for (std::uint32_t frame = 0; frame < signalFrames; ++frame)
    {
        const float leftSample = sineOutput[frame * 2];
        const float rightSample = sineOutput[frame * 2 + 1];
        assert(std::isfinite(leftSample) && std::isfinite(rightSample));
        leftSquareSum += static_cast<double>(leftSample) * leftSample;
        rightSquareSum += static_cast<double>(rightSample) * rightSample;
        leftPeak = (std::max)(leftPeak, std::abs(leftSample));
        rightPeak = (std::max)(rightPeak, std::abs(rightSample));
        if (frame > 0 && sineOutput[(frame - 1) * 2] <= 0.0f && leftSample > 0.0f)
            ++positiveZeroCrossings;
    }
    const double leftRms = std::sqrt(leftSquareSum / signalFrames);
    const double rightRms = std::sqrt(rightSquareSum / signalFrames);
    const double expectedPeak = signalAmplitude * 0.7071067811865476;
    const double expectedRms = expectedPeak / std::sqrt(2.0);
    const double measuredFrequency =
        static_cast<double>(positiveZeroCrossings) * signalRate / signalFrames;
    assert(sineOutput.size() == signalFrames * 2);
    assert(std::abs(leftPeak - expectedPeak) < 1.0e-4);
    assert(std::abs(rightPeak - expectedPeak) < 1.0e-4);
    assert(std::abs(leftRms - expectedRms) < 1.0e-4);
    assert(std::abs(rightRms - expectedRms) < 1.0e-4);
    assert(positiveZeroCrossings == 10);
    assert(std::abs(measuredFrequency - signalFrequency) < 0.01);
    signalMixer.ReleaseSource(signalSource);

    Audio::AudioDeviceClockSynchronizer clock;
    clock.Anchor(2 * Timeline::TicksPerSecond, 48000, 48000);
    assert(clock.TimelineAt(48000) == 2 * Timeline::TicksPerSecond);
    assert(clock.TimelineAt(96000) == 3 * Timeline::TicksPerSecond);
    clock.ApplyDriftCorrection(3 * Timeline::TicksPerSecond + 10000, 48000 + 48000);
    assert(clock.CorrectionPpm() > 0);
    assert(clock.TimelineAt(48000 + 96000) > 4 * Timeline::TicksPerSecond);

    // Deterministic long-run clock-drift regression: simulate one hour of device
    // frames with a +120 ppm device/master mismatch, applying correction every
    // 250 ms while a concurrent CPU-load worker runs.
    Audio::AudioDeviceClockSynchronizer longRunClock;
    longRunClock.Anchor(0, 0, 48000);
    constexpr std::uint64_t longRunSeconds = 60 * 60;
    constexpr std::uint64_t framesPerSecond = 48000;
    constexpr std::uint64_t observationFrames = framesPerSecond / 4;
    constexpr std::uint64_t devicePpm = 120;
    std::atomic<bool> syntheticLoadRunning{true};
    std::atomic<std::uint64_t> syntheticLoadWork{0};
    std::thread syntheticLoad([&] {
        while (syntheticLoadRunning.load(std::memory_order_acquire))
            syntheticLoadWork.fetch_add(1, std::memory_order_relaxed);
    });
    for (std::uint64_t second = 1; second <= longRunSeconds; ++second)
    {
        for (std::uint64_t quarter = 1; quarter <= 4; ++quarter)
        {
            const std::uint64_t nominalFrames = (second - 1) * framesPerSecond +
                quarter * observationFrames;
            const std::uint64_t actualFrames = nominalFrames +
                (nominalFrames * devicePpm) / 1000000;
            const auto masterTick = static_cast<Timeline::Tick>(
                static_cast<long double>(nominalFrames) * Timeline::TicksPerSecond / framesPerSecond);
            longRunClock.ApplyDriftCorrection(masterTick, actualFrames);
            const auto predicted = longRunClock.TimelineAt(actualFrames);
            const auto drift = masterTick - predicted;
            assert(std::abs(static_cast<long double>(drift)) <=
                static_cast<long double>(Timeline::TicksPerSecond / 20));
            assert(longRunClock.CorrectionPpm() >= -1000 &&
                longRunClock.CorrectionPpm() <= 1000);
        }
    }

    syntheticLoadRunning.store(false, std::memory_order_release);
    syntheticLoad.join();
    assert(syntheticLoadWork.load(std::memory_order_relaxed) > 0);

    Audio::AudioDeviceClockSynchronizer reverseClock;
    reverseClock.Anchor(0, 0, 48000);
    reverseClock.ApplyDriftCorrection(Timeline::TicksPerSecond - 10000, 48000);
    assert(reverseClock.CorrectionPpm() < 0);

    const int backpressure = mixer.AcquireSource();
    assert(backpressure >= 0);
    const std::array<float, 2> oneFrame{0.1f, 0.1f};
    for (std::size_t i = 0; i < Audio::TimelineAudioMixer::QueueCapacity; ++i)
        assert(mixer.Submit(backpressure, 200000 + static_cast<Timeline::Tick>(i * 300),
            oneFrame.data(), 1, 48000, 2, 1.0f, 0.0f));
    assert(!mixer.Submit(backpressure, 300000, oneFrame.data(), 1, 48000, 2, 1.0f, 0.0f));
    mixer.ReleaseSource(backpressure);

    // Retired clip sources must return to the fixed pool. Repeatedly acquiring
    // and releasing one slot must not exhaust the mixer's lifetime source budget.
    for (int iteration = 0; iteration < 64; ++iteration)
    {
        const int recycled = mixer.AcquireSource();
        assert(recycled >= 0);
        mixer.ReleaseSource(recycled);
    }

    // Retire a source while the callback thread is actively entering Mix().
    // ReleaseSource must wait for an in-flight mix section before recycling it.
    const int concurrentSource = mixer.AcquireSource();
    assert(concurrentSource >= 0);
    std::atomic<bool> runMixer{true};
    std::atomic<bool> mixerStarted{false};
    std::thread callback([&] {
        std::array<float, 128 * 2> callbackOutput{};
        mixerStarted.store(true, std::memory_order_release);
        while (runMixer.load(std::memory_order_acquire))
        {
            mixer.Mix(callbackOutput.data(), 128, 48000, 0);
            std::this_thread::yield();
        }
    });
    while (!mixerStarted.load(std::memory_order_acquire)) std::this_thread::yield();
    mixer.ReleaseSource(concurrentSource);
    runMixer.store(false, std::memory_order_release);
    callback.join();

    const auto stats = mixer.GetStats();
    assert(stats.mixedFrames >= 544);
    assert(stats.underrunFrames >= 64);
    assert(stats.rejectedBlocks == 0);
    assert(stats.queueFullEvents == 1);
    return 0;
}
