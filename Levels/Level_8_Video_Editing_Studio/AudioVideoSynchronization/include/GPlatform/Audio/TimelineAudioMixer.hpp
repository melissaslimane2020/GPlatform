#pragma once

#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Timeline/PlaybackController.hpp"
#include "GPlatform/Audio/AudioEngine.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <cstdint>
#include <thread>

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
            std::uint32_t sampleRate, double playbackRate = 1.0) noexcept
        {
            if (timelinePts < 0 || sampleRate == 0 || !std::isfinite(playbackRate) || playbackRate < 0.05 || playbackRate > 8.0) return;
            m_anchorTick.store(timelinePts, std::memory_order_relaxed);
            m_anchorFrame.store(deviceFrame, std::memory_order_relaxed);
            m_correctionPpm.store(0, std::memory_order_relaxed);
            m_playbackRateMillionths.store(static_cast<std::int32_t>(std::llround(playbackRate * 1000000.0)), std::memory_order_relaxed);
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
            const auto playbackRate = m_playbackRateMillionths.load(std::memory_order_relaxed);
            const long double ppm = static_cast<long double>(error) * rate * 1000000.0L /
                (static_cast<long double>(elapsedFrames) * Timeline::TicksPerSecond * playbackRate / 1000000.0L);
            const auto bounded = static_cast<std::int32_t>(std::clamp<long double>(ppm, -1000.0L, 1000.0L));
            const auto previous = m_correctionPpm.load(std::memory_order_relaxed);
            m_correctionPpm.store((previous * 7 + bounded) / 8, std::memory_order_relaxed);
        }

        [[nodiscard]] std::int32_t CorrectionPpm() const noexcept
        {
            return m_correctionPpm.load(std::memory_order_relaxed);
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
                deltaFrames * Timeline::TicksPerSecond / rate *
                (static_cast<long double>(m_playbackRateMillionths.load(std::memory_order_relaxed)) / 1000000.0L) * correction;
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
        std::atomic<std::int32_t> m_playbackRateMillionths{1000000};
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
            std::uint64_t queueFullEvents = 0;
        };

        struct GainControlStats
        {
            float targetGain = 1.0f;
            float appliedGain = 1.0f;
            float peakBeforeLimiter = 0.0f;
            float peakAfterLimiter = 0.0f;
            float limiterReductionDb = 0.0f;
            std::uint64_t limitedFrames = 0;
        };

        TimelineAudioMixer();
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
                    source.gainInitialized = false;
                    source.gainCurrentLeft = source.gainCurrentRight = 0.0f;
                    source.gainObservedLeft = source.gainObservedRight = 0.0f;
                    source.gainRampRemaining = 0;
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
            // Mix increments this counter before inspecting any source slot.
            // Waiting only on source.readers has an entry race: a callback can
            // observe enabled=true, be pre-empted before readers++, and resume
            // after the slot has been reset/reassigned. The global mix barrier
            // closes that window; readers remains a defensive per-slot check.
            while (m_mixReaders.load(std::memory_order_acquire) != 0 ||
                source.readers.load(std::memory_order_acquire) != 0)
                std::this_thread::yield();
            source.current = nullptr;
            source.currentOffset = 0;
            const auto write = source.write.load(std::memory_order_acquire);
            source.read.store(write, std::memory_order_release);
            source.write.store(0, std::memory_order_relaxed);
            source.read.store(0, std::memory_order_relaxed);
            // Publish the slot as free only after the callback has left and all
            // queue state has been reset. AcquireSource can then safely reuse it;
            // without this release, every clip ever played consumed one of the
            // fixed source slots for the entire lifetime of the mixer.
            source.allocated.store(false, std::memory_order_release);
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
                m_queueFullEvents.fetch_add(1, std::memory_order_relaxed);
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

        // Master gain is applied in the real-time mix callback with a 10 ms
        // ramp. Linear gain is bounded to 0..4 (+12.04 dB); invalid values
        // are rejected without changing the current target.
        [[nodiscard]] bool SetMasterGain(float gain) noexcept
        {
            if (!std::isfinite(gain) || gain < 0.0f || gain > 4.0f) return false;
            m_masterGainTarget.store(gain, std::memory_order_release);
            return true;
        }

        [[nodiscard]] bool SetMasterGainDb(float decibels) noexcept
        {
            if (!std::isfinite(decibels) || decibels < -60.0f || decibels > 12.0f) return false;
            return SetMasterGain(std::pow(10.0f, decibels / 20.0f));
        }

        void SetLimiterEnabled(bool enabled) noexcept
        {
            m_limiterEnabled.store(enabled, std::memory_order_release);
        }

        [[nodiscard]] bool SetLimiterCeiling(float ceiling) noexcept
        {
            if (!std::isfinite(ceiling) || ceiling < 0.1f || ceiling > 1.0f) return false;
            m_limiterCeiling.store(ceiling, std::memory_order_release);
            return true;
        }

        [[nodiscard]] GainControlStats GetGainControlStats() const noexcept
        {
            return {m_masterGainTarget.load(std::memory_order_relaxed),
                m_appliedGain.load(std::memory_order_relaxed),
                m_peakBeforeLimiter.load(std::memory_order_relaxed),
                m_peakAfterLimiter.load(std::memory_order_relaxed),
                m_limiterReductionDb.load(std::memory_order_relaxed),
                m_limitedFrames.load(std::memory_order_relaxed)};
        }

        // Device-clock driven mixer. The caller supplies the timeline PTS of
        // output frame zero. No mutexes, heap operations, or blocking calls occur.
        void SetPlaybackEnabled(bool enabled) noexcept { m_playbackEnabled.store(enabled, std::memory_order_release); }

        // Flush is a control-thread operation. Disable playback, wait for the
        // current callback to leave, then discard stale PTS blocks after seek/loop.
        void Flush() noexcept
        {
            m_playbackEnabled.store(false, std::memory_order_release);
            while (m_clockReaders.load(std::memory_order_acquire) != 0 ||
                m_mixReaders.load(std::memory_order_acquire) != 0) std::this_thread::yield();
            for (std::size_t i = 0; i < MaxSources; ++i)
            {
                auto& source = m_sources[i];
                source.current = nullptr;
                source.currentOffset = 0;
                source.read.store(source.write.load(std::memory_order_acquire), std::memory_order_release);
            }
        }

        void Mix(float* output, std::uint32_t frames, std::uint32_t sampleRate,
            Timeline::Tick firstTimelinePts) noexcept
        {
            if (output == nullptr || sampleRate == 0 || frames == 0) return;
            const std::size_t sampleCount = static_cast<std::size_t>(frames) * OutputChannels;
            m_mixReaders.fetch_add(1, std::memory_order_acq_rel);
            if (!m_playbackEnabled.load(std::memory_order_acquire))
            {
                std::fill_n(output, sampleCount, 0.0f);
                m_mixedFrames.fetch_add(frames, std::memory_order_relaxed);
                m_mixReaders.fetch_sub(1, std::memory_order_release);
                return;
            }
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
                m_mixReaders.fetch_sub(1, std::memory_order_release);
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
                    if (!source.gainInitialized)
                    {
                        source.gainCurrentLeft = source.gainObservedLeft = block->leftGain;
                        source.gainCurrentRight = source.gainObservedRight = block->rightGain;
                        source.gainInitialized = true;
                    }
                    else if (block->leftGain != source.gainObservedLeft ||
                        block->rightGain != source.gainObservedRight)
                    {
                        source.gainObservedLeft = block->leftGain;
                        source.gainObservedRight = block->rightGain;
                        source.gainRampRemaining = (std::max)(1u, sampleRate / 100u);
                        source.gainRampStepLeft = (source.gainObservedLeft - source.gainCurrentLeft) /
                            static_cast<float>(source.gainRampRemaining);
                        source.gainRampStepRight = (source.gainObservedRight - source.gainCurrentRight) /
                            static_cast<float>(source.gainRampRemaining);
                    }
                    if (source.gainRampRemaining != 0)
                    {
                        source.gainCurrentLeft += source.gainRampStepLeft;
                        source.gainCurrentRight += source.gainRampStepRight;
                        if (--source.gainRampRemaining == 0)
                        {
                            source.gainCurrentLeft = source.gainObservedLeft;
                            source.gainCurrentRight = source.gainObservedRight;
                        }
                    }
                    output[outputOffset] += block->samples[sourceOffset] * source.gainCurrentLeft;
                    output[outputOffset + 1] += block->samples[sourceOffset + 1] * source.gainCurrentRight;
                    coverage[frame] = 1;
                }
                source.readers.fetch_sub(1, std::memory_order_release);
            }

            // Sanitize the summed bus before gain/limiting so NaN/Inf cannot
            // poison the limiter envelope or escape to the device.
            float blockPeakBefore = 0.0f;
            for (std::size_t i = 0; i < sampleCount; ++i)
            {
                if (!std::isfinite(output[i])) output[i] = 0.0f;
                blockPeakBefore = (std::max)(blockPeakBefore, std::abs(output[i]));
            }

            const float requestedGain = m_masterGainTarget.load(std::memory_order_acquire);
            if (requestedGain != m_masterGainObservedTarget)
            {
                m_masterGainObservedTarget = requestedGain;
                m_masterGainRampRemaining = (std::max)(1u, sampleRate / 100u);
                m_masterGainRampStep = (requestedGain - m_masterGainCurrent) /
                    static_cast<float>(m_masterGainRampRemaining);
            }

            const bool limiterEnabled = m_limiterEnabled.load(std::memory_order_acquire);
            const float ceiling = m_limiterCeiling.load(std::memory_order_relaxed);
            const float releaseCoefficient = std::exp(-1.0f /
                (static_cast<float>(sampleRate) * m_limiterReleaseSeconds));
            std::uint64_t limitedFramesInBlock = 0;
            float blockPeakAfter = 0.0f;
            for (std::uint32_t frame = 0; frame < frames; ++frame)
            {
                if (m_masterGainRampRemaining != 0)
                {
                    m_masterGainCurrent += m_masterGainRampStep;
                    if (--m_masterGainRampRemaining == 0)
                        m_masterGainCurrent = m_masterGainObservedTarget;
                }

                const std::size_t offset = static_cast<std::size_t>(frame) * OutputChannels;
                const float left = output[offset] * m_masterGainCurrent;
                const float right = output[offset + 1] * m_masterGainCurrent;
                const float framePeak = (std::max)(std::abs(left), std::abs(right));
                float limiterTarget = 1.0f;
                if (limiterEnabled && framePeak > ceiling)
                    limiterTarget = ceiling / framePeak;

                // Instant attack prevents overshoot; exponential release avoids
                // pumping when the signal falls back below the ceiling.
                if (limiterTarget < m_limiterGain)
                    m_limiterGain = limiterTarget;
                else
                    m_limiterGain = 1.0f - (1.0f - m_limiterGain) * releaseCoefficient;

                float limitedLeft = left * m_limiterGain;
                float limitedRight = right * m_limiterGain;
                if (limiterEnabled)
                {
                    limitedLeft = std::clamp(limitedLeft, -ceiling, ceiling);
                    limitedRight = std::clamp(limitedRight, -ceiling, ceiling);
                }
                if (limiterEnabled && m_limiterGain < 0.9999f) ++limitedFramesInBlock;
                output[offset] = limitedLeft;
                output[offset + 1] = limitedRight;
                blockPeakAfter = (std::max)(blockPeakAfter,
                    (std::max)(std::abs(limitedLeft), std::abs(limitedRight)));
            }

            m_appliedGain.store(m_masterGainCurrent * m_limiterGain, std::memory_order_relaxed);
            m_peakBeforeLimiter.store(blockPeakBefore, std::memory_order_relaxed);
            m_peakAfterLimiter.store(blockPeakAfter, std::memory_order_relaxed);
            m_limiterReductionDb.store(m_limiterGain > 0.0f ?
                -20.0f * std::log10(m_limiterGain) : 120.0f, std::memory_order_relaxed);
            m_limitedFrames.fetch_add(limitedFramesInBlock, std::memory_order_relaxed);
            m_mixedFrames.fetch_add(frames, std::memory_order_relaxed);
            std::uint64_t uncovered = 0;
            for (std::uint32_t frame = 0; frame < frames; ++frame)
                if (coverage[frame] == 0) ++uncovered;
            if (anyActiveSource) m_underrunFrames.fetch_add(uncovered, std::memory_order_relaxed);
            m_mixReaders.fetch_sub(1, std::memory_order_release);
        }

        // Use this as AudioEngine::SetTimelinePcmCallback's callback and pass
        // a TimelineAudioMixer instance as its context.
        static void AudioEngineCallback(void* context, float* output, std::uint32_t frames,
            std::uint32_t channels, std::uint32_t sampleRate, std::uint64_t deviceFrameStart) noexcept
        {
            auto* mixer = static_cast<TimelineAudioMixer*>(context);
            if (mixer == nullptr || channels != OutputChannels) return;
            mixer->m_clockReaders.fetch_add(1, std::memory_order_acq_rel);
            if (mixer->m_playbackEnabled.load(std::memory_order_acquire))
                mixer->Mix(output, frames, sampleRate, mixer->m_clock.TimelineAt(deviceFrameStart));
            mixer->m_clockReaders.fetch_sub(1, std::memory_order_release);
        }

        void AnchorDeviceClock(Timeline::Tick masterTimelinePts, std::uint64_t deviceFrame,
            std::uint32_t sampleRate, double playbackRate = 1.0) noexcept
        {
            m_clock.Anchor(masterTimelinePts, deviceFrame, sampleRate, playbackRate);
        }

        void CorrectDeviceClock(Timeline::Tick masterTimelinePts, std::uint64_t deviceFrame) noexcept
        {
            m_clock.ApplyDriftCorrection(masterTimelinePts, deviceFrame);
        }

        [[nodiscard]] Timeline::Tick TimelinePositionAtDeviceFrame(std::uint64_t deviceFrame) const noexcept
        {
            return m_clock.TimelineAt(deviceFrame);
        }

        [[nodiscard]] std::int32_t ClockCorrectionPpm() const noexcept
        {
            return m_clock.CorrectionPpm();
        }

        [[nodiscard]] Stats GetStats() const noexcept
        {
            return {m_mixedFrames.load(std::memory_order_relaxed),
                m_underrunFrames.load(std::memory_order_relaxed),
                m_rejectedBlocks.load(std::memory_order_relaxed),
                m_queueFullEvents.load(std::memory_order_relaxed)};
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
            float gainCurrentLeft = 0.0f, gainCurrentRight = 0.0f;
            float gainObservedLeft = 0.0f, gainObservedRight = 0.0f;
            float gainRampStepLeft = 0.0f, gainRampStepRight = 0.0f;
            std::uint32_t gainRampRemaining = 0;
            bool gainInitialized = false;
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
        std::unique_ptr<Source[]> m_sources;
        std::atomic<bool> m_playbackEnabled{true};
        std::atomic<std::uint32_t> m_mixReaders{0};
        std::atomic<std::uint32_t> m_clockReaders{0};
        std::atomic<std::uint64_t> m_mixedFrames{0};
        std::atomic<std::uint64_t> m_underrunFrames{0};
        std::atomic<std::uint64_t> m_rejectedBlocks{0};
        std::atomic<std::uint64_t> m_queueFullEvents{0};
        std::atomic<float> m_masterGainTarget{1.0f};
        std::atomic<float> m_appliedGain{1.0f};
        std::atomic<float> m_peakBeforeLimiter{0.0f};
        std::atomic<float> m_peakAfterLimiter{0.0f};
        std::atomic<float> m_limiterReductionDb{0.0f};
        std::atomic<std::uint64_t> m_limitedFrames{0};
        std::atomic<bool> m_limiterEnabled{true};
        std::atomic<float> m_limiterCeiling{0.98f};
        float m_masterGainCurrent = 1.0f; // Audio callback thread only.
        float m_masterGainObservedTarget = 1.0f;
        float m_masterGainRampStep = 0.0f;
        std::uint32_t m_masterGainRampRemaining = 0;
        float m_limiterGain = 1.0f; // Audio callback thread only.
        float m_limiterReleaseSeconds = 0.1f;
    };

    inline TimelineAudioMixer::TimelineAudioMixer()
        : m_sources(std::make_unique<Source[]>(MaxSources))
    {
    }
}


namespace GPlatform::Audio
{
    // Couples PlaybackSnapshot to AudioEngine's device-frame clock. Call
    // Synchronize once per playback update; on seeks/loops it flushes stale PCM,
    // re-anchors the device clock, and then allows the callback to consume blocks.
    class TimelineAudioOutputBridge final
    {
    public:
        struct SynchronizationStats
        {
            Timeline::Tick masterTimelinePosition = 0;
            Timeline::Tick audioTimelinePosition = 0;
            Timeline::Tick driftTicks = 0;
            double driftMilliseconds = 0.0;
            std::int32_t correctionPpm = 0;
            std::uint64_t resynchronizationCount = 0;
            bool synchronized = false;
        };

        TimelineAudioOutputBridge(AudioEngine& engine, TimelineAudioMixer& mixer,
            std::uint32_t sampleRate) noexcept
            : m_engine(engine), m_mixer(mixer), m_sampleRate(sampleRate) {}
        ~TimelineAudioOutputBridge() { Detach(); }
        TimelineAudioOutputBridge(const TimelineAudioOutputBridge&) = delete;
        TimelineAudioOutputBridge& operator=(const TimelineAudioOutputBridge&) = delete;

        [[nodiscard]] bool Attach(const Timeline::PlaybackSnapshot& snapshot) noexcept
        {
            if (m_attached || m_sampleRate == 0) return false;
            m_mixer.SetPlaybackEnabled(false);
            if (!m_engine.SetTimelinePcmCallback(&TimelineAudioMixer::AudioEngineCallback, &m_mixer))
            {
                m_mixer.SetPlaybackEnabled(true);
                return false;
            }
            m_attached = true;
            Synchronize(snapshot);
            return true;
        }

        void ForceResynchronize(const Timeline::PlaybackSnapshot& snapshot) noexcept
        {
            if (!m_attached) return;
            m_wasPlaying = false;
            Synchronize(snapshot);
        }

        void Synchronize(const Timeline::PlaybackSnapshot& snapshot) noexcept
        {
            if (!m_attached) return;
            const auto deviceFrame = m_engine.GetTimelineDeviceFramePosition();
            if (snapshot.state != Timeline::PlaybackState::Playing)
            {
                m_syncStats.masterTimelinePosition = snapshot.position;
                m_syncStats.audioTimelinePosition = m_mixer.TimelinePositionAtDeviceFrame(deviceFrame);
                m_syncStats.driftTicks = snapshot.position - m_syncStats.audioTimelinePosition;
                m_syncStats.driftMilliseconds = static_cast<double>(m_syncStats.driftTicks) * 1000.0 /
                    static_cast<double>(Timeline::TicksPerSecond);
                m_syncStats.correctionPpm = m_mixer.ClockCorrectionPpm();
                m_syncStats.synchronized = false;
                m_mixer.SetPlaybackEnabled(false);
                if (snapshot.state == Timeline::PlaybackState::Stopped ||
                    snapshot.state == Timeline::PlaybackState::Ended)
                    m_mixer.Flush();
                m_wasPlaying = false;
                m_lastPosition = snapshot.position;
                m_lastDeviceFrame = deviceFrame;
                m_lastRate = snapshot.rate;
                return;
            }

            bool discontinuity = !m_wasPlaying || snapshot.position < m_lastPosition ||
                std::abs(snapshot.rate - m_lastRate) > 1.0e-6;
            if (deviceFrame < m_lastDeviceFrame) discontinuity = true;
            if (!discontinuity)
            {
                const long double expected = static_cast<long double>(m_lastPosition) +
                    static_cast<long double>(deviceFrame - m_lastDeviceFrame) *
                    Timeline::TicksPerSecond * m_lastRate / m_sampleRate;
                discontinuity = std::abs(expected - static_cast<long double>(snapshot.position)) >
                    static_cast<long double>(Timeline::TicksPerSecond / 20);
            }
            if (discontinuity)
            {
                ++m_syncStats.resynchronizationCount;
                m_mixer.Flush();
                m_mixer.AnchorDeviceClock(snapshot.position, deviceFrame, m_sampleRate, snapshot.rate);
            }
            else m_mixer.CorrectDeviceClock(snapshot.position, deviceFrame);
            m_mixer.SetPlaybackEnabled(true);
            m_syncStats.masterTimelinePosition = snapshot.position;
            m_syncStats.audioTimelinePosition = m_mixer.TimelinePositionAtDeviceFrame(deviceFrame);
            m_syncStats.driftTicks = snapshot.position - m_syncStats.audioTimelinePosition;
            m_syncStats.driftMilliseconds = static_cast<double>(m_syncStats.driftTicks) * 1000.0 /
                static_cast<double>(Timeline::TicksPerSecond);
            m_syncStats.correctionPpm = m_mixer.ClockCorrectionPpm();
            m_syncStats.synchronized = std::abs(m_syncStats.driftMilliseconds) <= 50.0;
            m_wasPlaying = true;
            m_lastPosition = snapshot.position;
            m_lastDeviceFrame = deviceFrame;
            m_lastRate = snapshot.rate;
        }

        void Detach() noexcept
        {
            if (!m_attached) return;
            m_mixer.SetPlaybackEnabled(false);
            (void)m_engine.SetTimelinePcmCallback(nullptr, nullptr);
            m_mixer.Flush();
            m_attached = false;
            m_wasPlaying = false;
        }

        [[nodiscard]] bool IsAttached() const noexcept { return m_attached; }
        [[nodiscard]] SynchronizationStats GetSynchronizationStats() const noexcept { return m_syncStats; }

    private:
        AudioEngine& m_engine;
        TimelineAudioMixer& m_mixer;
        std::uint32_t m_sampleRate = 48000;
        Timeline::Tick m_lastPosition = 0;
        std::uint64_t m_lastDeviceFrame = 0;
        double m_lastRate = 1.0;
        bool m_attached = false;
        bool m_wasPlaying = false;
        SynchronizationStats m_syncStats{};
    };
}
