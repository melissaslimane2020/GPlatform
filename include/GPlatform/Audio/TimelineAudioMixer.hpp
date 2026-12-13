#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace GPlatform::Audio
{
    // Fixed-capacity SPSC queues. One scheduler/control producer and one audio
    // callback consumer own each source queue. No queue operation allocates or waits.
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
                    source.enabled.store(true, std::memory_order_release);
                    source.current = nullptr;
                    source.currentOffset = 0;
                    source.write.store(0, std::memory_order_relaxed);
                    source.read.store(0, std::memory_order_relaxed);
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
            // Slots are intentionally not recycled while the device callback may be entering.\n            // A mixer instance has a bounded lifetime source budget.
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
            std::uint64_t suppliedFrames = 0;
            for (std::size_t sourceIndex = 0; sourceIndex < MaxSources; ++sourceIndex)
            {
                auto& source = m_sources[sourceIndex];
                if (!source.enabled.load(std::memory_order_acquire)) continue;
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

                    constexpr float halfPi = 1.57079632679489661923f;
                    const float leftGain = block->volume * std::cos((block->pan + 1.0f) * 0.5f * halfPi);
                    const float rightGain = block->volume * std::sin((block->pan + 1.0f) * 0.5f * halfPi);
                    const auto sourceOffset = static_cast<std::size_t>(sourceFrame) * OutputChannels;
                    const auto outputOffset = static_cast<std::size_t>(frame) * OutputChannels;
                    output[outputOffset] += block->samples[sourceOffset] * leftGain;
                    output[outputOffset + 1] += block->samples[sourceOffset + 1] * rightGain;
                    ++suppliedFrames;
                }
                source.readers.fetch_sub(1, std::memory_order_release);
            }

            for (std::size_t i = 0; i < sampleCount; ++i)
                if (!std::isfinite(output[i])) output[i] = 0.0f;
            m_mixedFrames.fetch_add(frames, std::memory_order_relaxed);
            if (suppliedFrames < frames)
                m_underrunFrames.fetch_add(frames - suppliedFrames, std::memory_order_relaxed);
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

        std::array<Source, MaxSources> m_sources{};
        std::atomic<std::uint64_t> m_mixedFrames{0};
        std::atomic<std::uint64_t> m_underrunFrames{0};
        std::atomic<std::uint64_t> m_rejectedBlocks{0};
        std::atomic<std::uint64_t> m_droppedBlocks{0};
    };
}
