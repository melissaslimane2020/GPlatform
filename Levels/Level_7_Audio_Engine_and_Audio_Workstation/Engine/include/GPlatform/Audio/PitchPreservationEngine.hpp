#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace GPlatform::Audio
{
    // WSOLA (Waveform Similarity Overlap-Add) time stretching. Processing is
    // performed on the decoder/control thread, never on the real-time device callback.
    // Input/output are interleaved float PCM. The analysis hop changes with the
    // requested duration while waveform periods are retained by overlap alignment.
    class PitchPreservationEngine final
    {
    public:
        struct Configuration
        {
            std::uint32_t windowMilliseconds = 20;
            std::uint32_t searchMilliseconds = 5;
        };

        [[nodiscard]] static bool Process(const float* input, std::uint32_t inputFrames,
            std::uint32_t channels, std::uint32_t sampleRate, double playbackRate,
            std::vector<float>& output, Configuration configuration) noexcept
        {
            output.clear();
            if (!input || inputFrames == 0 || channels == 0 || channels > 8 ||
                sampleRate == 0 || !std::isfinite(playbackRate) ||
                playbackRate < 0.05 || playbackRate > 8.0 ||
                configuration.windowMilliseconds < 8 || configuration.windowMilliseconds > 80 ||
                configuration.searchMilliseconds > 20)
                return false;

            try
            {
                if (std::abs(playbackRate - 1.0) < 1.0e-6)
                {
                    output.assign(input, input + static_cast<std::size_t>(inputFrames) * channels);
                    return true;
                }

                const long double requested = static_cast<long double>(inputFrames) / playbackRate;
                if (!std::isfinite(static_cast<double>(requested)) || requested < 1.0L ||
                    requested > static_cast<long double>((std::numeric_limits<std::uint32_t>::max)()))
                    return false;
                const auto outputFrames = static_cast<std::uint32_t>(std::llround(requested));
                const std::uint32_t configuredWindow = (std::max)(std::uint32_t{32},
                    sampleRate * configuration.windowMilliseconds / 1000);
                // Short decoder packets need a shorter analysis grain so several
                // WSOLA hops can cover the packet instead of truncating its tail.
                const std::uint32_t adaptiveWindow = (std::max)(std::uint32_t{32}, outputFrames / 6);
                const std::uint32_t window = (std::min)(configuredWindow, adaptiveWindow);
                const std::uint32_t grain = (std::min)(window, inputFrames);
                const std::uint32_t overlap = (std::min)(grain - 1,
                    (std::max)(std::uint32_t{16}, grain / 2));
                const std::uint32_t synthesisHop = grain - overlap;
                if (synthesisHop == 0) return false;
                const std::uint32_t search = sampleRate * configuration.searchMilliseconds / 1000;
                output.resize(static_cast<std::size_t>(outputFrames) * channels);

                const auto copyFrames = (std::min)(grain, outputFrames);
                std::copy_n(input, static_cast<std::size_t>(copyFrames) * channels, output.data());
                if (copyFrames == outputFrames) return true;

                std::uint32_t outputPosition = copyFrames;
                long double expectedInputPosition = synthesisHop * playbackRate;
                while (outputPosition < outputFrames)
                {
                    const std::uint32_t remaining = outputFrames - outputPosition;
                    const std::uint32_t availableOverlap = (std::min)(overlap, outputPosition);
                    const std::uint32_t availableGrain = (std::min)(grain, remaining + availableOverlap);
                    if (availableGrain <= availableOverlap) break;

                    const auto maxStart = inputFrames > availableGrain ? inputFrames - availableGrain : 0;
                    const auto expected = static_cast<std::int64_t>(std::llround(expectedInputPosition));
                    const auto low = static_cast<std::uint32_t>((std::max<std::int64_t>)(0, expected - search));
                    const auto high = static_cast<std::uint32_t>((std::min<std::int64_t>)(
                        maxStart, expected + static_cast<std::int64_t>(search)));
                    std::uint32_t bestStart = (std::min)(static_cast<std::uint32_t>(
                        (std::max<std::int64_t>)(0, expected)), maxStart);
                    long double bestScore = -std::numeric_limits<long double>::infinity();

                    for (std::uint32_t candidate = low; candidate <= high; ++candidate)
                    {
                        long double dot = 0.0L, referenceEnergy = 1.0e-12L, candidateEnergy = 1.0e-12L;
                        for (std::uint32_t frame = 0; frame < availableOverlap; frame += 2)
                        {
                            long double referenceMono = 0.0L, candidateMono = 0.0L;
                            for (std::uint32_t channel = 0; channel < channels; ++channel)
                            {
                                const float a = output[static_cast<std::size_t>(
                                    outputPosition - availableOverlap + frame) * channels + channel];
                                const float b = input[static_cast<std::size_t>(candidate + frame) * channels + channel];
                                referenceMono += a;
                                candidateMono += b;
                            }
                            referenceMono /= channels;
                            candidateMono /= channels;
                            dot += referenceMono * candidateMono;
                            referenceEnergy += referenceMono * referenceMono;
                            candidateEnergy += candidateMono * candidateMono;
                        }
                        const long double score = dot / std::sqrt(referenceEnergy * candidateEnergy);
                        const auto candidateDistance = std::abs(
                            static_cast<std::int64_t>(candidate) - expected);
                        const auto bestDistance = std::abs(
                            static_cast<std::int64_t>(bestStart) - expected);
                        if (score > bestScore + 1.0e-7L ||
                            (std::abs(score - bestScore) <= 1.0e-7L &&
                                candidateDistance < bestDistance))
                        {
                            bestScore = score;
                            bestStart = candidate;
                        }
                        if (candidate == high) break; // Avoid unsigned wrap at UINT32_MAX.
                    }

                    if (remaining <= availableOverlap)
                    {
                        for (std::uint32_t frame = 0; frame < availableOverlap; ++frame)
                        {
                            const float blend = static_cast<float>(frame + 1) /
                                static_cast<float>(availableOverlap + 1);
                            for (std::uint32_t channel = 0; channel < channels; ++channel)
                            {
                                const auto destination = static_cast<std::size_t>(
                                    outputPosition - availableOverlap + frame) * channels + channel;
                                const auto source = static_cast<std::size_t>(bestStart + frame) * channels + channel;
                                output[destination] = output[destination] * (1.0f - blend) + input[source] * blend;
                            }
                        }
                        const auto appendFrames = (std::min)(remaining, availableGrain - availableOverlap);
                        for (std::uint32_t frame = 0; frame < appendFrames; ++frame)
                            for (std::uint32_t channel = 0; channel < channels; ++channel)
                                output[static_cast<std::size_t>(outputPosition + frame) * channels + channel] =
                                    input[static_cast<std::size_t>(bestStart + availableOverlap + frame) * channels + channel];
                        outputPosition += appendFrames;
                        break;
                    }

                    const auto actualOverlap = availableOverlap;
                    for (std::uint32_t frame = 0; frame < actualOverlap; ++frame)
                    {
                        const float blend = static_cast<float>(frame + 1) /
                            static_cast<float>(actualOverlap + 1);
                        for (std::uint32_t channel = 0; channel < channels; ++channel)
                        {
                            const auto destination = static_cast<std::size_t>(
                                outputPosition - availableOverlap + frame) * channels + channel;
                            const auto source = static_cast<std::size_t>(bestStart + frame) * channels + channel;
                            output[destination] = output[destination] * (1.0f - blend) + input[source] * blend;
                        }
                    }

                    const auto appendFrames = (std::min)(remaining, availableGrain - actualOverlap);
                    for (std::uint32_t frame = 0; frame < appendFrames; ++frame)
                    {
                        for (std::uint32_t channel = 0; channel < channels; ++channel)
                        {
                            output[static_cast<std::size_t>(outputPosition + frame) * channels + channel] =
                                input[static_cast<std::size_t>(bestStart + availableOverlap + frame) * channels + channel];
                        }
                    }
                    if (appendFrames == 0) break;
                    outputPosition += appendFrames;
                    expectedInputPosition = static_cast<long double>(bestStart) +
                        static_cast<long double>(synthesisHop) * playbackRate;
                }

                // At very short tails, repeat the final finite sample rather than
                // leaving uninitialized output or introducing a pitch-changing resample.
                if (outputPosition < outputFrames)
                {
                    for (std::uint32_t frame = outputPosition; frame < outputFrames; ++frame)
                        for (std::uint32_t channel = 0; channel < channels; ++channel)
                            output[static_cast<std::size_t>(frame) * channels + channel] =
                                output[static_cast<std::size_t>(outputPosition - 1) * channels + channel];
                }
                for (float& sample : output)
                    if (!std::isfinite(sample)) sample = 0.0f;
                return output.size() == static_cast<std::size_t>(outputFrames) * channels;
            }
            catch (...)
            {
                output.clear();
                return false;
            }
        }

        [[nodiscard]] static bool Process(const float* input, std::uint32_t inputFrames,
            std::uint32_t channels, std::uint32_t sampleRate, double playbackRate,
            std::vector<float>& output) noexcept
        {
            return Process(input, inputFrames, channels, sampleRate, playbackRate,
                output, Configuration{});
        }
    };
}
