#include "GPlatform/Audio/TimelineAudioMixer.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <atomic>
#include <thread>

int main()
{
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

    Audio::AudioDeviceClockSynchronizer clock;
    clock.Anchor(2 * Timeline::TicksPerSecond, 48000, 48000);
    assert(clock.TimelineAt(48000) == 2 * Timeline::TicksPerSecond);
    assert(clock.TimelineAt(96000) == 3 * Timeline::TicksPerSecond);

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
