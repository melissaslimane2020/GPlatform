#include "GPlatform/Creator/ScreenRecorder.hpp"

#include <cassert>
#include <cstdint>
#include <limits>
#include <type_traits>

int main()
{
    using namespace GPlatform::Creator;

    // Configuration defaults are part of the public capture contract.
    const ScreenRecordingConfig config{};
    assert(config.outputPath.empty());
    assert(config.width == 0 && config.height == 0);
    assert(config.framesPerSecond == 30);
    assert(config.bitrateBitsPerSecond == 12'000'000);
    assert(config.sourceX == 0 && config.sourceY == 0);
    assert(config.sourceWidth == 0 && config.sourceHeight == 0);
    assert(config.adapterIndex == 0 && config.outputIndex == 0);
    assert(config.regionX == 0 && config.regionY == 0);
    assert(config.regionWidth == 0 && config.regionHeight == 0);
    assert(config.videoEncoderPreference == VideoEncoderPreference::PreferHardware);
    assert(config.captureSystemAudio);
    assert(config.captureMicrophone);
    assert(config.microphoneDeviceId.empty());
    assert(config.systemAudioDeviceId.empty());

    // Zero-sized displays and crops are always invalid.
    assert(!IsCaptureRegionWithinDisplay(0, 1, 0, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1, 0, 0, 0, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, 0, 0, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 0, 0, 2, 0));

    // Exact right/bottom edges are accepted; one-pixel overflow is rejected.
    assert(IsCaptureRegionWithinDisplay(1920, 1080, 1918, 1078, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 1919, 1078, 2, 2));
    assert(!IsCaptureRegionWithinDisplay(1920, 1080, 1918, 1079, 2, 2));

    // Large unsigned extents must not wrap during the bounds calculation.
    assert(!IsCaptureRegionWithinDisplay(
        1920, 1080, 1, 1,
        (std::numeric_limits<std::uint32_t>::max)(),
        (std::numeric_limits<std::uint32_t>::max)()));
    assert(!IsCaptureRegionWithinDisplay(
        (std::numeric_limits<std::uint32_t>::max)(),
        (std::numeric_limits<std::uint32_t>::max)(),
        (std::numeric_limits<std::int32_t>::max)(),
        (std::numeric_limits<std::int32_t>::max)(), 2, 2));

    // The public state/statistics structures have deterministic initial values.
    const RecordingStats stats{};
    assert(stats.state == RecordingState::Idle);
    assert(stats.framesWritten == 0 && stats.droppedFrames == 0);
    assert(stats.lastError.empty() && stats.outputPath.empty());
    assert(stats.width == 0 && stats.height == 0 && stats.framesPerSecond == 0);
    assert(stats.videoEncoderName.empty());
    assert(!stats.hardwareVideoEncoder);
    assert(stats.videoEncoderKind == VideoEncoderKind::Unknown);
    assert(!stats.systemAudioCaptured && !stats.microphoneCaptured);
    assert(stats.systemAudioDiscontinuities == 0);
    assert(stats.microphoneAudioDiscontinuities == 0);
    assert(!stats.mp4Validated && stats.mp4ValidationSummary.empty());

    static_assert(!std::is_copy_constructible_v<ScreenRecorder>);
    static_assert(!std::is_copy_assignable_v<ScreenRecorder>);
    return 0;
}
