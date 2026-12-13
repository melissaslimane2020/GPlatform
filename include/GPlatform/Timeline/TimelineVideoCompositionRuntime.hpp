#pragma once
#include "GPlatform/Media/MediaFoundationDecoder.hpp"
#include <cstdint>
#include <vector>
namespace GPlatform::Timeline {
struct TimelineVideoCompositionLayer {
    const Media::DecodedSample* frame = nullptr;
    std::uint32_t trackOrder = 0;
    float opacity = 1.0f;
};
// Deterministic RGB32 compositor; larger track orders are drawn above smaller orders.
// The output PTS is the timeline clock, while source samples retain their own PTS.
class TimelineVideoCompositionRuntime final {
public:
    [[nodiscard]] bool Compose(Tick timelinePts,
        const std::vector<TimelineVideoCompositionLayer>& layers,
        Media::DecodedSample& output) const noexcept;
};
}
