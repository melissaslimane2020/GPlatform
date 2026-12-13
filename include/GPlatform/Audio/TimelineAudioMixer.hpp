#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <cstdint>

namespace GPlatform::Audio
{
    // Fixed-capacity SPSC queues. One scheduler/control producer and one audio
    // callback consumer own each source queue. No queue operation allocates or waits.

    // Maps the monotonically increasing device-frame counter to the timeline
    // clock. Re-anchor from PlaybackSnapshot on seeks/loops; ApplyDriftCorrection
    // gently adjusts the mapping during continuous playback.
    class AudioDeviceClockSynchronizer final
    {
    public:
        void Anchor(Timeline::Tick timelinePts, std::uint64_t deviceFrame,
            std::uint32_t sampleRate) noexcept
        {
            if (timelinePts < 0 || sampleRate == 0) return;
            m_anchorTick.store(timelinePts, std::memory_order_relaxed);
            m_anchorFrame.store(deviceFrame, std::memory_order_relaxed);
            m_correctionPpm.store(0, std::memory_order_relaxed);
            m_sampleRate.store(sampleRate, std::memory_order_release);
        }

        void ApplyDriftCorrection(Timeline::Tick masterPts, std::uint64_t deviceFrame) noexcept
        {
            const auto rate = m_sampleRate.load(std::memory_order_acquire);
            if (rate == 0 || masterPts < 0) return;
            const auto predicted = TimelineAt(deviceFrame);
            const auto error = masterPts - predicted;
            const auto anchorFrame = m_anchorFrame.load(std::memory_order_relaxed);
            if (deviceFrame <= anchorFrame) return;
            const auto elapsedFrames = deviceFrame - anchorFrame;
            if (elapsedFrames < rate / 4) return;
            const long double ppm = static_cast<long double>(error) * rate * 1000000.0L /
                (static_cast<long double>(elapsedFrames) * Timeline::TicksPerSecond);
            const auto bounded = static_cast<std::int32_t>(std::clamp<long double>(ppm, -1000.0L, 1000.0L));
            const auto previous = m_correctionPpm.load(std::memory_order_relaxed);
            m_correctionPpm.store((previous * 7 + bounded) / 8, std::memory_order_relaxed);
            m_anchorTick.store(masterPts, std::memory_order_relaxed);
            m_anchorFrame.store(deviceFrame, std::memory_order_relaxed);
        }

        [[nodiscard]] Timeline::Tick TimelineAt(std::uint64_t deviceFrame) const noexcept
        {
            const auto rate = m_sampleRate.load(std::memory_order_acquire);
            if (rate == 0) return 0;
            const auto anchorFrame = m_anchorFrame.load(std::memory_order_relaxed);
            const auto anchorTick = m_anchorTick.load(std::memory_order_relaxed);
            const long double deltaFrames = deviceFrame >= anchorFrame ?
                static_cast<long double>(deviceFrame - anchorFrame) :
                -static_cast<long double>(anchorFrame - deviceFrame);
            const long double correction = 1.0L +
                static_cast<long double>(m_correctionPpm.load(std::memory_order_relaxed)) / 1000000.0L;
            const long double ticks = static_cast<long double>(anchorTick) +
                deltaFrames * Timeline::TicksPerSecond / rate * correction;
            if (ticks <= 0.0L) return 0;
            if (ticks >= static_cast<long double>((std::numeric_limits<Timeline::Tick>::max)()))
                return (std::numeric_limits<Timeline::Tick>::max)();
            return static_cast<Timeline::Tick>(ticks);
        }

    private:
        std::atomic<Timeline::Tick> m_anchorTick{0};
        std::atomic<std::uint64_t> m_anchorFrame{0};
        std::atomic<std::uint32_t> m_sampleRate{0};
        std::atomic<std::int32_t> m_correctionPpm{0};
    };

    class TimelineAudioMixer final
    {
    public:
        static constexpr std::size_t MaxSources = 16;
        static constexpr std::size_t QueueCapacity = 8;
        static constexpr std::size_t MaxFramesPerBlock = 2048;
        static constexpr std::uint32_t OutputChannels = 2;

        struct Stats
        {
            std::uint64_t mixedFrames = 0;
            std::uint64_t underrunFrames = 0;
            std::uint64_t rejectedBlocks = 0;
            std::uint64_t droppedBlocks = 0;
        };

        TimelineAudioMixer() = default;
        TimelineAudioMixer(const TimelineAudioMixer&) = delete;
        TimelineAudioMixer& operator=(const TimelineAudioMixer&) = delete;

        [[nodiscard]] int AcquireSource() noexcept
        {
            for (std::size_t i = 0; i < MaxSources; ++i)
            {
                bool expected = false;
                if (m_sources[i].allocated.compare_exchange_strong(
                    expected, true, std::memory_order_acq_rel))
                {
                    auto& source = m_sources[i];
                    source.enabled.store(false, std::memory_order_relaxed);
                    source.current = nullptr;
                    source.currentOffset = 0;
                    source.write.store(0, std::memory_order_relaxed);
                    source.read.store(0, std::memory_order_relaxed);
                    source.enabled.store(true, std::memory_order_release);
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // Call from a control thread after the source decoder has stopped publishing.
        // The audio callback never blocks; this waits only for an in-flight source read.
        void ReleaseSource(int sourceIndex) noexcept
        {
            if (!ValidSource(sourceIndex)) return;
            auto& source = m_sources[static_cast<std::size_t>(sourceIndex)];
            source.enabled.store(false, std::memory_order_release);
            while (source.readers.load(std::memory_order_acquire) != 0) {}
            source.current = nullptr;
            source.currentOffset = 0;
            source.read.store(source.write.load(std::memory_order_acquire), std::memory_order_release);
            // Slots are intentionally not recycled while the device callback may be entering.
            // A mixer instance has a bounded lifetime source budget.
        }

        // Samples must already be interleaved float32 stereo at outputSampleRate.
        // This copy happens on the decoder/scheduler thread, never in the callback.
        [[nodiscard]] bool Submit(int sourceIndex, Timeline::Tick timelinePts,
            const float* samples, std::uint32_t frames, std::uint32_t sampleRate,
            std::uint32_t channels, float volume, float pan) noexcept
        {
            if (!ValidSource(sourceIndex) || timelinePts < 0 || samples == nullptr ||
                frames == 0 || frames > MaxFramesPerBlock || sampleRate == 0 ||
                channels != OutputChannels || !std::isfinite(volume) || volume < 0.0f ||
                !std::isfinite(pan) || pan < -1.0f || pan > 1.0f)
            {
                m_rejectedBlocks.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            auto& source = m_sources[static_cast<std::size_t>(sourceIndex)];
            if (!source.enabled.load(std::memory_order_acquire)) return false;
            const std::uint64_t write = source.write.load(std::memory_order_relaxed);
            const std::uint64_t read = source.read.load(std::memory_order_acquire);
            if (write - read >= QueueCapacity)
            {
                m_droppedBlocks.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            Block& block = source.blocks[static_cast<std::size_t>(write % QueueCapacity)];
            block.pts = timelinePts;
            block.frames = frames;
            block.sampleRate = sampleRate;
            block.volume = volume;
            block.pan = pan;
            constexpr float halfPi = 1.57079632679489661923f;
            block.leftGain = volume * std::cos((pan + 1.0f) * 0.5f * halfPi);
            block.rightGain = volume * std::sin((pan + 1.0f) * 0.5f * halfPi);
            std::copy_n(samples, static_cast<std::size_t>(frames) * OutputChannels, block.samples.data());
            source.write.store(write + 1, std::memory_order_release);
            return true;
        }

        // Device-clock driven mixer. The caller supplies the timeline PTS of
        // output frame zero. No mutexes, heap operations, or blocking calls occur.
        void Mix(float* output, std::uint32_t frames, std::uint32_t sampleRate,
            Timeline::Tick firstTimelinePts) noexcept
        {
            if (output == nullptr || sampleRate == 0 || frames == 0) return;
            const std::size_t sampleCount = static_cast<std::size_t>(frames) * OutputChannels;
            std::fill_n(output, sampleCount, 0.0f);
            if (frames > MaxFramesPerBlock)
            {
                std::uint32_t offset = 0;
                while (offset < frames)
                {
                    const auto chunk = (std::min)(static_cast<std::uint32_t>(MaxFramesPerBlock), frames - offset);
                    const Timeline::Tick chunkPts = firstTimelinePts +
                        static_cast<Timeline::Tick>((static_cast<std::uint64_t>(offset) *
                            Timeline::TicksPerSecond) / sampleRate);
                    Mix(output + static_cast<std::size_t>(offset) * OutputChannels,
                        chunk, sampleRate, chunkPts);
                    offset += chunk;
                }
                return;
            }
            std::array<std::uint8_t, MaxFramesPerBlock> coverage{};
            bool anyActiveSource = false;
            for (std::size_t sourceIndex = 0; sourceIndex < MaxSources; ++sourceIndex)
            {
                auto& source = m_sources[sourceIndex];
                if (!source.enabled.load(std::memory_order_acquire)) continue;
                anyActiveSource = true;
                source.readers.fetch_add(1, std::memory_order_acq_rel);
                if (!source.enabled.load(std::memory_order_acquire))
                {
                    source.readers.fetch_sub(1, std::memory_order_release);
                    continue;
                }

                for (std::uint32_t frame = 0; frame < frames; ++frame)
                {
                    const Timeline::Tick tick = firstTimelinePts +
                        static_cast<Timeline::Tick>((static_cast<std::uint64_t>(frame) *
                            static_cast<std::uint64_t>(Timeline::TicksPerSecond)) / sampleRate);
                    const Block* block = CurrentBlock(source);
                    while (block != nullptr && BlockEnd(*block) <= tick)
                    {
                        PopCurrentBlock(source);
                        block = CurrentBlock(source);
                    }
                    if (block == nullptr || tick < block->pts) continue;

                    const auto offsetTicks = tick - block->pts;
                    const auto sourceFrame = static_cast<std::uint64_t>(offsetTicks) * block->sampleRate /
                        static_cast<std::uint64_t>(Timeline::TicksPerSecond);
                    if (sourceFrame >= block->frames) continue;

                                        const auto sourceOffset = static_cast<std::size_t>(sourceFrame) * OutputChannels;
                    const auto outputOffset = static_cast<std::size_t>(frame) * OutputChannels;
                    output[outputOffset] += block->samples[sourceOffset] * block->leftGain;
                    output[outputOffset + 1] += block->samples[sourceOffset + 1] * block->rightGain;
                    coverage[frame] = 1;
                }
                source.readers.fetch_sub(1, std::memory_order_release);
            }

            for (std::size_t i = 0; i < sampleCount; ++i)
                if (!std::isfinite(output[i])) output[i] = 0.0f;
            m_mixedFrames.fetch_add(frames, std::memory_order_relaxed);
            std::uint64_t uncovered = 0;
            for (std::uint32_t frame = 0; frame < frames; ++frame)
                if (coverage[frame] == 0) ++uncovered;
            if (anyActiveSource) m_underrunFrames.fetch_add(uncovered, std::memory_order_relaxed);
        }

        // Use this as AudioEngine::SetTimelinePcmCallback's callback and pass
        // a TimelineAudioMixer instance as its context.
        static void AudioEngineCallback(void* context, float* output, std::uint32_t frames,
            std::uint32_t channels, std::uint32_t sampleRate, std::uint64_t deviceFrameStart) noexcept
        {
            auto* mixer = static_cast<TimelineAudioMixer*>(context);
            if (mixer == nullptr || channels != OutputChannels) return;
            mixer->Mix(output, frames, sampleRate, mixer->m_clock.TimelineAt(deviceFrameStart));
        }

        void AnchorDeviceClock(Timeline::Tick masterTimelinePts, std::uint64_t deviceFrame,
            std::uint32_t sampleRate) noexcept
        {
            m_clock.Anchor(masterTimelinePts, deviceFrame, sampleRate);
        }

        void CorrectDeviceClock(Timeline::Tick masterTimelinePts, std::uint64_t deviceFrame) noexcept
        {
            m_clock.ApplyDriftCorrection(masterTimelinePts, deviceFrame);
        }

        [[nodiscard]] Stats GetStats() const noexcept
        {
            return {m_mixedFrames.load(std::memory_order_relaxed),
                m_underrunFrames.load(std::memory_order_relaxed),
                m_rejectedBlocks.load(std::memory_order_relaxed),
                m_droppedBlocks.load(std::memory_order_relaxed)};
        }

    private:
        struct Block
        {
            Timeline::Tick pts = 0;
            std::uint32_t frames = 0;
            std::uint32_t sampleRate = 0;
            float volume = 1.0f;
            float pan = 0.0f;
            float leftGain = 0.70710678f;
            float rightGain = 0.70710678f;
            std::array<float, MaxFramesPerBlock * OutputChannels> samples{};
        };
        struct Source
        {
            std::array<Block, QueueCapacity> blocks{};
            std::atomic<std::uint64_t> write{0};
            std::atomic<std::uint64_t> read{0};
            std::atomic<std::uint32_t> readers{0};
            std::atomic<bool> allocated{false};
            std::atomic<bool> enabled{false};
            const Block* current = nullptr;
            std::uint32_t currentOffset = 0;
        };

        [[nodiscard]] static bool ValidSource(int index) noexcept
        {
            return index >= 0 && static_cast<std::size_t>(index) < MaxSources;
        }
        [[nodiscard]] static Timeline::Tick BlockEnd(const Block& block) noexcept
        {
            return block.pts + static_cast<Timeline::Tick>(
                (static_cast<std::uint64_t>(block.frames) * Timeline::TicksPerSecond) / block.sampleRate);
        }
        [[nodiscard]] static const Block* CurrentBlock(Source& source) noexcept
        {
            if (source.current != nullptr) return source.current;
            const auto read = source.read.load(std::memory_order_relaxed);
            if (read == source.write.load(std::memory_order_acquire)) return nullptr;
            source.current = &source.blocks[static_cast<std::size_t>(read % QueueCapacity)];
            return source.current;
        }
        static void PopCurrentBlock(Source& source) noexcept
        {
            source.current = nullptr;
            source.read.fetch_add(1, std::memory_order_release);
        }

        AudioDeviceClockSynchronizer m_clock{};
        std::array<Source, MaxSources> m_sources{};
        std::atomic<std::uint64_t> m_mixedFrames{0};
        std::atomic<std::uint64_t> m_underrunFrames{0};
        std::atomic<std::uint64_t> m_rejectedBlocks{0};
        std::atomic<std::uint64_t> m_droppedBlocks{0};
    };
}
