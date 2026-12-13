#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <iostream>

using namespace GPlatform;

static Media::DecodedSample MakePixel(std::uint8_t b, std::uint8_t g,
    std::uint8_t r, std::uint8_t a) {
    Media::DecodedSample frame;
    frame.kind = Media::DecoderStreamKind::Video;
    frame.width = 1;
    frame.height = 1;
    frame.strideBytes = 4;
    frame.data = {static_cast<std::byte>(b), static_cast<std::byte>(g),
        static_cast<std::byte>(r), static_cast<std::byte>(a)};
    return frame;
}

static std::uint8_t Channel(const Media::DecodedSample& frame, std::size_t index) {
    return std::to_integer<std::uint8_t>(frame.data[index]);
}

int main() {
    using namespace Timeline;
    const auto input = MakePixel(64, 96, 128, 173);
    Media::DecodedSample output;

    ColorCorrectionParameters neutral;
    assert(ApplyColorCorrection(input, neutral, output));
    assert(output.width == 1 && output.height == 1);
    assert(Channel(output, 3) == 173);
    assert(Channel(output, 0) == 64);
    assert(Channel(output, 1) == 96);
    assert(Channel(output, 2) == 128);

    TimelineVideoCompositionRuntime composition;
    TimelineVisualEffectsEngine evaluator(composition);
    TimelineVisualEffect stackEntry;
    stackEntry.type = TimelineVisualEffectType::ColorCorrection;
    stackEntry.colorCorrection.exposureStops = 1.0;
    assert(evaluator.ApplyEffects(input, {stackEntry}, output));
    assert(Channel(output, 2) > Channel(input, 2));
    assert(Channel(output, 3) == Channel(input, 3));

    ColorCorrectionParameters exposure;
    exposure.exposureStops = 1.0;
    assert(ApplyColorCorrection(input, exposure, output));
    assert(Channel(output, 0) > Channel(input, 0));
    assert(Channel(output, 1) > Channel(input, 1));
    assert(Channel(output, 2) > Channel(input, 2));
    assert(Channel(output, 3) == Channel(input, 3));

    ColorCorrectionParameters contrast;
    contrast.contrast = 1.5;
    contrast.saturation = 0.0;
    assert(ApplyColorCorrection(input, contrast, output));
    assert(Channel(output, 0) == Channel(output, 1));
    assert(Channel(output, 1) == Channel(output, 2));

    ColorCorrectionParameters mapped;
    mapped.exposureStops = 4.0;
    mapped.toneMap = ColorToneMap::Aces;
    assert(ApplyColorCorrection(input, mapped, output));
    assert(Channel(output, 0) <= 255 && Channel(output, 1) <= 255 &&
        Channel(output, 2) <= 255);

    ColorCorrectionParameters invalid;
    invalid.gamma[1] = 0.0;
    assert(!ApplyColorCorrection(input, invalid, output));
    assert(output.data.empty());

    auto malformed = input;
    malformed.strideBytes = 3;
    assert(!ApplyColorCorrection(malformed, neutral, output));

    assert(ColorScience::SrgbToLinear(0.0) == 0.0);
    assert(ColorScience::LinearToSrgb(0.0) == 0.0);
    const double linear = ColorScience::SrgbToLinear(0.5);
    assert(std::abs(ColorScience::LinearToSrgb(linear) - 0.5) < 1e-12);

    std::cout << "Timeline color correction reference tests passed.\n";
    return 0;
}
