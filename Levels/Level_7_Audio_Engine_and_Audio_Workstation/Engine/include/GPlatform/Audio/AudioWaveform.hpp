#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
#include <utility>

namespace GPlatform::Audio
{
    struct AudioWaveformBucket
    {
        float peak = 0.0f;
        float rms = 0.0f;
        std::uint32_t frameCount = 0;
    };

    struct AudioWaveformLevel
    {
        std::uint32_t framesPerBucket = 0;
        std::vector<std::vector<AudioWaveformBucket>> channels;
    };

    // Immutable-after-build, multi-resolution waveform data derived from decoded
    // interleaved float PCM. The builder runs on a worker/control thread, never
    // from the real-time audio callback.
    class AudioWaveformData final
    {
    public:
        [[nodiscard]] bool Build(std::span<const float> interleavedPcm,
            std::uint32_t sampleRate, std::uint32_t channelCount,
            std::uint32_t baseBucketFrames = 256) 
        {
            Clear();
            if (interleavedPcm.empty() || sampleRate == 0 || channelCount == 0 ||
                channelCount > 8 || baseBucketFrames == 0 ||
                baseBucketFrames > (std::numeric_limits<std::uint32_t>::max)() / 2 ||
                interleavedPcm.size() % channelCount != 0)
                return false;

            for (const float sample : interleavedPcm)
                if (!std::isfinite(sample)) return false;

            m_frameCount = interleavedPcm.size() / channelCount;
            if (m_frameCount > (std::numeric_limits<std::uint32_t>::max)()) { Clear(); return false; }
            if (m_frameCount == 0) { Clear(); return false; }
            m_sampleRate = sampleRate;
            m_channelCount = channelCount;

            AudioWaveformLevel first;
            first.framesPerBucket = baseBucketFrames;
            first.channels.resize(channelCount);
            const std::size_t bucketCount =
                1 + (m_frameCount - 1) / baseBucketFrames;

            for (std::uint32_t channel = 0; channel < channelCount; ++channel)
            {
                auto& buckets = first.channels[channel];
                buckets.reserve(bucketCount);
                for (std::size_t begin = 0; begin < m_frameCount; begin += baseBucketFrames)
                {
                    const std::size_t end = (std::min)(m_frameCount,
                        begin + static_cast<std::size_t>(baseBucketFrames));
                    float peak = 0.0f;
                    double squareSum = 0.0;
                    for (std::size_t frame = begin; frame < end; ++frame)
                    {
                        const float sample = interleavedPcm[frame * channelCount + channel];
                        peak = (std::max)(peak, std::abs(sample));
                        squareSum += static_cast<double>(sample) * sample;
                    }
                    const auto count = static_cast<std::uint32_t>(end - begin);
                    buckets.push_back({peak,
                        static_cast<float>(std::sqrt(squareSum / count)), count});
                }
            }
            m_levels.push_back(std::move(first));

            while (m_levels.back().channels.front().size() > 1)
            {
                const auto& previous = m_levels.back();
                AudioWaveformLevel next;
                next.framesPerBucket = previous.framesPerBucket <= (std::numeric_limits<std::uint32_t>::max)() / 2
                    ? previous.framesPerBucket * 2 : (std::numeric_limits<std::uint32_t>::max)();
                next.channels.resize(channelCount);
                for (std::uint32_t channel = 0; channel < channelCount; ++channel)
                {
                    const auto& source = previous.channels[channel];
                    auto& destination = next.channels[channel];
                    destination.reserve((source.size() + 1) / 2);
                    for (std::size_t i = 0; i < source.size(); i += 2)
                    {
                        const auto& a = source[i];
                        if (i + 1 == source.size())
                        {
                            destination.push_back(a);
                            continue;
                        }
                        const auto& b = source[i + 1];
                        const std::uint32_t count = a.frameCount + b.frameCount;
                        const double energy =
                            static_cast<double>(a.rms) * a.rms * a.frameCount +
                            static_cast<double>(b.rms) * b.rms * b.frameCount;
                        destination.push_back({
                            (std::max)(a.peak, b.peak),
                            static_cast<float>(std::sqrt(energy / count)),
                            count
                        });
                    }
                }
                m_levels.push_back(std::move(next));
                if (m_levels.back().framesPerBucket == UINT32_MAX) break;
            }
            return true;
        }

        void Clear() noexcept
        {
            m_levels.clear();
            m_frameCount = 0;
            m_sampleRate = 0;
            m_channelCount = 0;
        }

        [[nodiscard]] bool Empty() const noexcept { return m_frameCount == 0; }
        [[nodiscard]] std::size_t FrameCount() const noexcept { return m_frameCount; }
        [[nodiscard]] std::uint32_t SampleRate() const noexcept { return m_sampleRate; }
        [[nodiscard]] std::uint32_t ChannelCount() const noexcept { return m_channelCount; }
        [[nodiscard]] double DurationSeconds() const noexcept
        {
            return m_sampleRate ? static_cast<double>(m_frameCount) / m_sampleRate : 0.0;
        }
        [[nodiscard]] std::size_t LevelCount() const noexcept { return m_levels.size(); }
        [[nodiscard]] const AudioWaveformLevel* GetLevel(std::size_t level) const noexcept
        {
            return level < m_levels.size() ? &m_levels[level] : nullptr;
        }
        [[nodiscard]] const AudioWaveformBucket* GetBucket(std::size_t level,
            std::uint32_t channel, std::size_t bucket) const noexcept
        {
            const auto* data = GetLevel(level);
            if (!data || channel >= data->channels.size() ||
                bucket >= data->channels[channel].size()) return nullptr;
            return &data->channels[channel][bucket];
        }

        // Select the coarsest level that does not exceed the requested number
        // of source frames represented by one display pixel.
        [[nodiscard]] std::size_t SelectLevelForPixelWidth(
            double framesPerPixel) const noexcept
        {
            if (m_levels.empty() || !(framesPerPixel > 0.0)) return 0;
            std::size_t selected = 0;
            for (std::size_t i = 1; i < m_levels.size(); ++i)
            {
                if (static_cast<double>(m_levels[i].framesPerBucket) > framesPerPixel)
                    break;
                selected = i;
            }
            return selected;
        }

    private:
        std::vector<AudioWaveformLevel> m_levels;
        std::size_t m_frameCount = 0;
        std::uint32_t m_sampleRate = 0;
        std::uint32_t m_channelCount = 0;
    };
}
