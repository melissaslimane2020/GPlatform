#pragma once
#include <cstdint>
#include <limits>
namespace GPlatform::Audio {
enum class AudioClockDomain : std::uint8_t { DeviceOutput, EngineMix, AudioSource, WorkstationTimeline };
// Exact frame-derived time. The represented value is
// wholeSeconds + fractionalFrames / sampleRate; no per-block rounding is
// performed, so callers can derive time from an absolute frame position without
// accumulating floating-point or nanosecond truncation drift.
struct AudioFrameTime {
    std::uint64_t wholeSeconds = 0;
    std::uint32_t fractionalFrames = 0;
    std::uint32_t sampleRate = 0;
    bool available = false;

    [[nodiscard]] bool IsValid() const noexcept {
        return available && sampleRate != 0 && fractionalFrames < sampleRate;
    }

    [[nodiscard]] double Seconds() const noexcept {
        return IsValid()
            ? static_cast<double>(wholeSeconds) +
                static_cast<double>(fractionalFrames) / static_cast<double>(sampleRate)
            : 0.0;
    }

    // Returns floor(time * 1e9). The rational fields remain the authoritative
    // representation when sub-nanosecond precision is required.
    [[nodiscard]] bool ToNanoseconds(std::uint64_t& nanoseconds) const noexcept {
        nanoseconds = 0;
        if (!IsValid()) return false;
        constexpr std::uint64_t NanosecondsPerSecond = 1000000000ull;
        if (wholeSeconds > (std::numeric_limits<std::uint64_t>::max)() / NanosecondsPerSecond)
            return false;
        const std::uint64_t wholeNanoseconds = wholeSeconds * NanosecondsPerSecond;
        const std::uint64_t fractionalNanoseconds =
            (static_cast<std::uint64_t>(fractionalFrames) * NanosecondsPerSecond) / sampleRate;
        if (wholeNanoseconds > (std::numeric_limits<std::uint64_t>::max)() - fractionalNanoseconds)
            return false;
        nanoseconds = wholeNanoseconds + fractionalNanoseconds;
        return true;
    }
};

[[nodiscard]] inline bool AudioFrameToTime(std::uint64_t framePosition,
    std::uint32_t sampleRate, AudioFrameTime& time) noexcept {
    time = {};
    if (sampleRate == 0) return false;
    time.wholeSeconds = framePosition / sampleRate;
    time.fractionalFrames = static_cast<std::uint32_t>(framePosition % sampleRate);
    time.sampleRate = sampleRate;
    time.available = true;
    return true;
}

struct AudioClockPosition {
    AudioClockDomain domain = AudioClockDomain::EngineMix;
    std::uint64_t framePosition = 0;
    std::uint32_t sampleRate = 0;
    bool available = false;
    [[nodiscard]] AudioFrameTime Time() const noexcept {
        AudioFrameTime time{};
        if (available) (void)AudioFrameToTime(framePosition, sampleRate, time);
        return time;
    }
    [[nodiscard]] double Seconds() const noexcept { return Time().Seconds(); }
};
[[nodiscard]] inline bool ConvertAudioFrameDeltaWithRemainder(std::uint64_t frames,
    std::uint32_t sourceSampleRate, std::uint32_t targetSampleRate, std::uint32_t remainder,
    std::uint64_t& convertedFrames, std::uint32_t& convertedRemainder) noexcept {
    convertedFrames = 0; convertedRemainder = 0;
    if (sourceSampleRate == 0 || targetSampleRate == 0 || remainder >= sourceSampleRate) return false;
    const std::uint64_t wholeSeconds = frames / sourceSampleRate;
    const std::uint64_t remainingFrames = frames % sourceSampleRate;
    if (wholeSeconds > (std::numeric_limits<std::uint64_t>::max)() / targetSampleRate) return false;
    const std::uint64_t wholeTargetFrames = wholeSeconds * targetSampleRate;
    const std::uint64_t fractionalNumerator = remainingFrames * static_cast<std::uint64_t>(targetSampleRate) + remainder;
    const std::uint64_t fractionalTargetFrames = fractionalNumerator / sourceSampleRate;
    if (wholeTargetFrames > (std::numeric_limits<std::uint64_t>::max)() - fractionalTargetFrames) return false;
    convertedFrames = wholeTargetFrames + fractionalTargetFrames;
    convertedRemainder = static_cast<std::uint32_t>(fractionalNumerator % sourceSampleRate);
    return true;
}
[[nodiscard]] inline bool ConvertAudioFrameDelta(std::uint64_t frames, std::uint32_t sourceSampleRate,
    std::uint32_t targetSampleRate, std::uint64_t& convertedFrames) noexcept {
    std::uint32_t remainder = 0;
    return ConvertAudioFrameDeltaWithRemainder(frames, sourceSampleRate, targetSampleRate, 0, convertedFrames, remainder);
}
struct AudioClockMapping {
    AudioClockDomain sourceDomain = AudioClockDomain::WorkstationTimeline, targetDomain = AudioClockDomain::EngineMix;
    std::uint32_t sourceSampleRate = 0, targetSampleRate = 0;
    std::uint64_t sourceAnchorFrame = 0, targetAnchorFrame = 0;
    [[nodiscard]] bool IsValid() const noexcept { return sourceSampleRate != 0 && targetSampleRate != 0; }
    [[nodiscard]] bool MapSourceToTarget(std::uint64_t sourceFrame, std::uint64_t& targetFrame) const noexcept {
        targetFrame = 0; if (!IsValid()) return false;
        std::uint64_t delta = 0;
        if (sourceFrame >= sourceAnchorFrame) {
            if (!ConvertAudioFrameDelta(sourceFrame-sourceAnchorFrame,sourceSampleRate,targetSampleRate,delta) ||
                targetAnchorFrame > (std::numeric_limits<std::uint64_t>::max)()-delta) return false;
            targetFrame=targetAnchorFrame+delta; return true;
        }
        if (!ConvertAudioFrameDelta(sourceAnchorFrame-sourceFrame,sourceSampleRate,targetSampleRate,delta) || delta>targetAnchorFrame) return false;
        targetFrame=targetAnchorFrame-delta; return true;
    }
    [[nodiscard]] bool MapSourceToTarget(const AudioClockPosition& source, AudioClockPosition& target) const noexcept {
        target = {};
        if (!source.available || source.domain != sourceDomain || source.sampleRate != sourceSampleRate) return false;
        std::uint64_t mappedFrame = 0;
        if (!MapSourceToTarget(source.framePosition, mappedFrame)) return false;
        target = {targetDomain, mappedFrame, targetSampleRate, true};
        return true;
    }
    [[nodiscard]] bool MapTargetToSource(std::uint64_t targetFrame, std::uint64_t& sourceFrame) const noexcept {
        sourceFrame=0; if (!IsValid()) return false;
        std::uint64_t delta=0;
        if (targetFrame>=targetAnchorFrame) {
            if (!ConvertAudioFrameDelta(targetFrame-targetAnchorFrame,targetSampleRate,sourceSampleRate,delta) ||
                sourceAnchorFrame>(std::numeric_limits<std::uint64_t>::max)()-delta) return false;
            sourceFrame=sourceAnchorFrame+delta; return true;
        }
        if (!ConvertAudioFrameDelta(targetAnchorFrame-targetFrame,targetSampleRate,sourceSampleRate,delta) || delta>sourceAnchorFrame) return false;
        sourceFrame=sourceAnchorFrame-delta; return true;
    }
    [[nodiscard]] bool MapTargetToSource(const AudioClockPosition& target, AudioClockPosition& source) const noexcept {
        source = {};
        if (!target.available || target.domain != targetDomain || target.sampleRate != targetSampleRate) return false;
        std::uint64_t mappedFrame = 0;
        if (!MapTargetToSource(target.framePosition, mappedFrame)) return false;
        source = {sourceDomain, mappedFrame, sourceSampleRate, true};
        return true;
    }
};
struct AudioEngineClockSnapshot {
    AudioClockPosition deviceOutput{}, engineMix{};
    std::uint64_t deviceCallbackCount=0, observedMonotonicNanoseconds=0, deviceOutputGeneration=0;
    bool deviceOutputActive=false;
};
struct AudioSourceClockSnapshot {
    AudioClockPosition source{};
    std::uint64_t engineMixFrame=0;
    std::uint32_t engineMixSampleRate=0;
};
} // namespace GPlatform::Audio
