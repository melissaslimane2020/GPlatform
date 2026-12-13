#include "GPlatform/Timeline/TimelineEngine.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include "GPlatform/Timeline/TimelineVisualEffectsEngine.hpp"

#include <cassert>
#include <cstddef>
#include <array>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace GPlatform;
using namespace GPlatform::Timeline;

static Media::DecodedSample Pixel(std::uint8_t b, std::uint8_t g, std::uint8_t r) {
    Media::DecodedSample frame;
    frame.kind = Media::DecoderStreamKind::Video;
    frame.width = frame.height = 1;
    frame.strideBytes = 4;
    frame.data = {static_cast<std::byte>(b), static_cast<std::byte>(g),
        static_cast<std::byte>(r), static_cast<std::byte>(255)};
    return frame;
}

int main() {
    const char* cubeText =
        "TITLE \"Identity combined LUT\"\n"
        "LUT_1D_SIZE 2\n"
        "LUT_3D_SIZE 2\n"
        "DOMAIN_MIN 0 0 0\n"
        "DOMAIN_MAX 1 1 1\n"
        "0 0 0\n1 1 1\n"
        "0 0 0\n1 0 0\n0 1 0\n1 1 0\n"
        "0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    CubeLut lut;
    std::istringstream cube(cubeText);
    std::string error;
    assert(lut.Parse(cube, &error));
    assert(lut.Size1D() == 2 && lut.Size3D() == 2);
    const auto tetra = lut.Apply({0.25, 0.5, 0.75}, CubeInterpolation::Tetrahedral);
    const auto tri = lut.Apply({0.25, 0.5, 0.75}, CubeInterpolation::Trilinear);
    for (std::size_t c = 0; c < 3; ++c) {
        assert((std::abs(tetra[c] - std::array<double,3>{0.25,0.5,0.75}[c]) < 1e-9));
        assert((std::abs(tri[c] - std::array<double,3>{0.25,0.5,0.75}[c]) < 1e-9));
    }

    std::istringstream invalidCube("LUT_3D_SIZE 2\n0 0 0\n");
    CubeLut invalidLut;
    assert(!invalidLut.Parse(invalidCube, &error));
    assert(!invalidLut.IsValid());

    ColorGradingParameters grading;
    grading.master.points = {{0.0,0.0},{0.5,0.65},{1.0,1.0}};
    grading.shadows.offset = {0.05,0.0,-0.05};
    grading.shadows.strength = 0.5;
    grading.hueBands[0].hueShiftDegrees = 12.0;
    const auto lutFile = std::filesystem::temp_directory_path() / "gplatform-identity-test.cube";
    { std::ofstream file(lutFile); file << cubeText; }
    grading.lutReference = lutFile.string();
    grading.lutIntensity = 0.65;
    grading.lutInterpolation = CubeInterpolation::Trilinear;
    grading.hueBands[0].saturation = 1.2;
    assert(ColorGradingDetail::Valid(grading));
    auto input = Pixel(48, 96, 180);
    Media::DecodedSample output;
    assert(ApplyColorGrading(input, grading, output));
    assert(output.data.size() == input.data.size());
    assert(std::to_integer<unsigned char>(output.data[3]) == 255);

    ColorGradingParameters lutGrading;
    lutGrading.lutReference = (std::filesystem::temp_directory_path() / "gplatform-missing-lut.cube").string();
    assert(ApplyColorGrading(input, lutGrading, output, &lut));
    assert(!ApplyColorGrading(input, lutGrading, output, nullptr));

    TimelineEngine timeline;
    assert(timeline.SetDuration(5 * TicksPerSecond));
    const auto track = timeline.AddTrack(TrackType::Video, "V1");
    assert(track);
    const auto clip = timeline.AddClip(*track, "grading-source", 0,
        4 * TicksPerSecond, 0);
    assert(clip);
    ColorCorrectionParameters correction;
    correction.exposureStops = 0.5;
    correction.temperature = 0.15;
    assert(timeline.SetColorCorrection(*clip, correction));
    assert(timeline.SetColorGrading(*clip, grading));
    assert(timeline.CanUndo());
    assert(timeline.Undo());
    assert(ColorGradingDetail::IsNeutral(timeline.Snapshot().clips[0].colorGrading));
    assert(timeline.Redo());

    TimelineVideoCompositionRuntime composition;
    TimelineVisualEffectsEngine evaluator(composition);
    Media::DecodedSample evaluatedFrame;
    assert(evaluator.EvaluateTimelineFrame(timeline, TicksPerSecond,
        [&](const ActiveClip&, Media::DecodedSample& frame) { frame = input; return true; },
        {}, evaluatedFrame));
    assert(evaluatedFrame.data != input.data);
    const auto file = std::filesystem::temp_directory_path() / "gplatform-color-grading-roundtrip.gtimeline";
    assert(TimelineSerializer::Save(timeline, file));
    TimelineEngine restored;
    assert(TimelineSerializer::Load(restored, file));
    const auto state = restored.Snapshot();
    assert(state.clips.size() == 1);
    assert(state.clips[0].colorCorrection.exposureStops == 0.5);\n    assert(state.clips[0].colorCorrection.temperature == 0.15);\n    assert(state.clips[0].colorGrading.master.points.size() == 3);
    assert(state.clips[0].colorGrading.shadows.strength == 0.5);
    assert(state.clips[0].colorGrading.hueBands[0].hueShiftDegrees == 12.0);
    assert(state.clips[0].colorGrading.lutIntensity == 0.65);
    assert(state.clips[0].colorGrading.lutInterpolation == CubeInterpolation::Trilinear);
    assert(state.clips[0].colorGrading.lutReference == lutFile.string());
    std::error_code ec;
    std::filesystem::remove(file, ec);
    std::filesystem::remove(lutFile, ec);
    return 0;
}
