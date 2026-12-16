#pragma once
#include "GPlatform/Media/MediaFoundationDecoder.hpp"
#include "GPlatform/Timeline/TimelineEngine.hpp"
#include <cstdint>
#include <vector>

namespace GPlatform::Timeline {
struct TimelineVideoCompositionLayer {
    const Media::DecodedSample* frame = nullptr;
    std::uint32_t trackOrder = 0;
    float opacity = 1.0f;
};

// CPU reference transitions operate on the decoder's BGRA/RGB32 byte layout.
// progress is normalized timeline time in [0,1]. The output PTS is supplied
// explicitly by the caller and never inferred from either source sample.
class TimelineVideoCompositionRuntime final {
public:
    [[nodiscard]] bool Compose(Tick timelinePts,
        const std::vector<TimelineVideoCompositionLayer>& layers,
        Media::DecodedSample& output) const noexcept;

    // Produces one frame from an outgoing/incoming pair. Both frames must have
    // matching dimensions and valid BGRA row storage. This deterministic CPU
    // path is also the pixel-accurate reference for future GPU implementations.
    [[nodiscard]] bool ComposeTransition(Tick timelinePts,
        const Media::DecodedSample& outgoing,
        const Media::DecodedSample& incoming,
        TimelineTransitionType type, double progress,
        Media::DecodedSample& output) const noexcept;
};
}
