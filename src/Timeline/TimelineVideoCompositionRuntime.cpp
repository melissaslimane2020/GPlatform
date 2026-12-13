#include "GPlatform/Timeline/TimelineVideoCompositionRuntime.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
namespace GPlatform::Timeline {
bool TimelineVideoCompositionRuntime::Compose(const Tick timelinePts,
    const std::vector<TimelineVideoCompositionLayer>& layers,
    Media::DecodedSample& output) const noexcept {
    output = {};
    if (timelinePts < 0 || layers.empty()) return false;
    try {
        std::vector<const TimelineVideoCompositionLayer*> ordered;
        ordered.reserve(layers.size());
        std::uint32_t width = 0, height = 0;
        Tick duration = (std::numeric_limits<Tick>::max)();
        for (const auto& layer : layers) {
            if (!layer.frame || layer.frame->kind != Media::DecoderStreamKind::Video ||
                !std::isfinite(layer.opacity) || layer.frame->width == 0 || layer.frame->height == 0 ||
                layer.frame->width > 16384 || layer.frame->height > 16384 || layer.frame->strideBytes <= 0)
                return false;
            const auto& f = *layer.frame;
            const std::uint64_t row = static_cast<std::uint64_t>(f.width) * 4U;
            const std::uint64_t stride = static_cast<std::uint32_t>(f.strideBytes);
            if (stride < row || stride * f.height > f.data.size()) return false;
            if (layer.opacity <= 0.0f) continue;
            width = (std::max)(width, f.width); height = (std::max)(height, f.height);
            if (f.duration > 0) duration = (std::min)(duration, f.duration);
            ordered.push_back(&layer);
        }
        if (ordered.empty() || width == 0 || height == 0) return false;
        const std::uint64_t bytes = static_cast<std::uint64_t>(width) * height * 4U;
        if (bytes > (std::numeric_limits<std::size_t>::max)()) return false;
        std::stable_sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
            return a->trackOrder < b->trackOrder;
        });
        Media::DecodedSample result;
        result.kind = Media::DecoderStreamKind::Video;
        result.presentationTime = timelinePts;
        result.duration = duration == (std::numeric_limits<Tick>::max)() ? 0 : duration;
        result.width = width; result.height = height;
        result.strideBytes = static_cast<std::int32_t>(width * 4U);
        result.data.assign(static_cast<std::size_t>(bytes), std::byte{0});
        for (const auto* layer : ordered) {
            const auto& f = *layer->frame;
            const float alpha = (std::clamp)(layer->opacity, 0.0f, 1.0f);
            if (alpha <= 0.0f) continue;
            const auto sourceStride = static_cast<std::size_t>(f.strideBytes);
            for (std::uint32_t y = 0; y < height; ++y) {
                const auto sy = static_cast<std::uint32_t>((static_cast<std::uint64_t>(y) * f.height) / height);
                const auto* src = f.data.data() + static_cast<std::size_t>(sy) * sourceStride;
                auto* dst = result.data.data() + static_cast<std::size_t>(y) * result.strideBytes;
                for (std::uint32_t x = 0; x < width; ++x) {
                    const auto sx = static_cast<std::uint32_t>((static_cast<std::uint64_t>(x) * f.width) / width);
                    const auto so = static_cast<std::size_t>(sx) * 4U, d = static_cast<std::size_t>(x) * 4U;
                    for (std::size_t c = 0; c < 3; ++c) {
                        const auto fg = std::to_integer<unsigned char>(src[so + c]);
                        const auto bg = std::to_integer<unsigned char>(dst[d + c]);
                        const float value = static_cast<float>(fg) * alpha + static_cast<float>(bg) * (1.0f-alpha);
                        dst[d+c] = static_cast<std::byte>(static_cast<unsigned char>(
                            (std::clamp)(std::lround(value), 0L, 255L)));
                    }
                    dst[d+3] = std::byte{0xff};
                }
            }
        }
        output = std::move(result);
        return true;
    } catch (...) { output = {}; return false; }
}
}
