#include <GPlatform/Audio/AudioMixingGraph.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace GPlatform::Audio;

static void VerifySendTapPointsAndAuxReturns() {
    AudioMixingGraph graph;
    assert(graph.AddBus({1, AudioMixingGraph::Kind::Track, 0.5f, -1.0f}));
    assert(graph.AddBus({2, AudioMixingGraph::Kind::AuxReturn}));
    assert(graph.AddBus({3, AudioMixingGraph::Kind::AuxReturn}));
    assert(graph.AddBus({4, AudioMixingGraph::Kind::AuxReturn}));
    assert(graph.AddBus({5, AudioMixingGraph::Kind::Master}));
    assert(graph.AddSend({1, 2, 1.0f, AudioMixingGraph::Tap::PreFader}));
    assert(graph.AddSend({1, 3, 1.0f, AudioMixingGraph::Tap::PostFaderPrePan}));
    assert(graph.AddSend({1, 4, 1.0f, AudioMixingGraph::Tap::PostFaderPostPan}));
    assert(graph.AddSend({2, 5, 1.0f}));
    assert(graph.AddSend({3, 5, 1.0f}));
    assert(graph.AddSend({4, 5, 1.0f}));
    assert(graph.Compile());

    std::array<float, 16> source{};
    std::array<float, 16> preFaderReturn{};
    std::array<float, 16> postFaderPrePanReturn{};
    std::array<float, 16> postFaderPostPanReturn{};
    std::array<float, 16> master{};
    source.fill(0.5f);
    std::array<float*, 5> buffers{source.data(), preFaderReturn.data(),
        postFaderPrePanReturn.data(), postFaderPostPanReturn.data(), master.data()};
    assert(graph.ProcessBlock(buffers.data(), buffers.size(), 8, 2, 48000));

    assert(std::abs(source[0] - 0.5f * 0.5f * 1.41421356f) < 0.0001f);
    assert(std::abs(source[1]) < 0.0001f);
    assert(std::abs(preFaderReturn[0] - 0.5f) < 0.0001f);
    assert(std::abs(preFaderReturn[1] - 0.5f) < 0.0001f);
    assert(std::abs(postFaderPrePanReturn[0] - 0.25f) < 0.0001f);
    assert(std::abs(postFaderPrePanReturn[1] - 0.25f) < 0.0001f);
    assert(std::abs(postFaderPostPanReturn[0] - 0.5f * 0.5f * 1.41421356f) < 0.0001f);
    assert(std::abs(postFaderPostPanReturn[1]) < 0.0001f);
    assert(std::abs(master[0] - 1.0f) < 0.0001f);
    assert(std::abs(master[1] - 0.75f) < 0.0001f);
}

static void VerifyBusToBusRoutingAndFloatingPointHeadroom() {
    AudioMixingGraph graph;
    assert(graph.AddBus({10, AudioMixingGraph::Kind::Track}));
    assert(graph.AddBus({11, AudioMixingGraph::Kind::Track}));
    assert(graph.AddBus({12, AudioMixingGraph::Kind::AuxReturn}));
    assert(graph.AddBus({13, AudioMixingGraph::Kind::Track}));
    assert(graph.AddBus({14, AudioMixingGraph::Kind::Master}));
    assert(graph.AddSend({10, 11, 1.0f}));
    assert(graph.AddSend({11, 12, 1.0f}));
    assert(graph.AddSend({13, 12, 1.0f}));
    assert(graph.AddSend({12, 14, 1.0f}));
    assert(!graph.AddSend({10, 14, 1.0f,
        static_cast<AudioMixingGraph::Tap>(255)}));
    assert(graph.Compile());

    std::array<float, 16> firstTrack{};
    std::array<float, 16> secondTrack{};
    std::array<float, 16> auxiliary{};
    std::array<float, 16> thirdTrack{};
    std::array<float, 16> master{};
    firstTrack.fill(0.75f);
    thirdTrack.fill(0.75f);
    std::array<float*, 5> buffers{firstTrack.data(), secondTrack.data(),
        auxiliary.data(), thirdTrack.data(), master.data()};
    assert(graph.ProcessBlock(buffers.data(), buffers.size(), 8, 2, 48000));
    assert(std::abs(secondTrack[0] - 0.75f) < 0.0001f);
    assert(std::abs(auxiliary[0] - 1.5f) < 0.0001f);
    assert(std::abs(master[0] - 1.0f) < 0.0001f);

    AudioMixingGraph::Meter auxiliaryMeter{};
    AudioMixingGraph::Meter masterMeter{};
    assert(graph.GetMeter(12, auxiliaryMeter));
    assert(graph.GetMeter(14, masterMeter));
    assert(std::abs(auxiliaryMeter.peak - 1.5f) < 0.0001f);
    assert(auxiliaryMeter.clipped == 0);
    assert(masterMeter.clipped > 0);
}

int main() {
    AudioMixingGraph graph;
    assert(graph.AddBus({1, AudioMixingGraph::Kind::Track, 1, 0, false, true}));
    assert(graph.AddBus({2, AudioMixingGraph::Kind::AuxReturn}));
    assert(graph.AddBus({3, AudioMixingGraph::Kind::Master}));
    assert(graph.AddSend({1, 2, 0.5f}));
    assert(graph.AddSend({2, 3, 1}));
    assert(graph.Compile());
    std::array<float, 16> a{}, b{}, c{};
    a.fill(0.25f);
    std::array<float*, 3> p{a.data(), b.data(), c.data()};
    assert(!graph.ProcessBlock(p.data(), 3, 8, 2, 44100));
    assert(!graph.ProcessBlock(p.data(), 3, 8, 6, 48000));
    assert(graph.ProcessBlock(p.data(), 3, 8, 2, 48000));
    assert(std::abs(c[0] - 0.125f) < 0.0001f);
    AudioMixingGraph::Meter meter{};
    assert(graph.GetMeter(3, meter));
    assert(std::isfinite(meter.truePeak));

    AudioMixingGraph sidechain;
    assert(sidechain.AddBus({10, AudioMixingGraph::Kind::Track}));
    assert(sidechain.AddBus({11, AudioMixingGraph::Kind::Track}));
    assert(sidechain.AddBus({12, AudioMixingGraph::Kind::Master}));
    assert(sidechain.AddSend({10, 12, 1}));
    assert(sidechain.AddSend({11, 12, 1}));
    assert(sidechain.SetSidechain(11, {10, -30, 8, 0.001f, 0.05f}));
    assert(sidechain.Compile());
    std::array<float, 16> key{}, pad{}, sum{};
    key.fill(0.8f);
    pad.fill(0.5f);
    std::array<float*, 3> q{key.data(), pad.data(), sum.data()};
    assert(sidechain.ProcessBlock(q.data(), 3, 8, 2, 48000));
    assert(pad[4] < 0.5f);

    AudioMixingGraph cycle;
    assert(cycle.AddBus({20, AudioMixingGraph::Kind::Group}));
    assert(cycle.AddBus({21, AudioMixingGraph::Kind::AuxReturn}));
    assert(cycle.AddBus({22, AudioMixingGraph::Kind::Master}));
    assert(cycle.AddSend({20, 21, 1}));
    assert(cycle.AddSend({21, 20, 1}));
    assert(cycle.AddSend({21, 22, 1}));
    assert(!cycle.Compile());

    AudioAutomationModeState mode;
    mode.SetMode(AudioMixingGraph::AutomationMode::Touch);
    assert(!mode.ShouldWrite(true));
    mode.BeginTouch();
    assert(mode.ShouldWrite(true));
    mode.EndTouch();
    assert(!mode.ShouldWrite(true));

    AudioMasteringProcessor mastering;
    assert(mastering.Configure({}));
    std::array<float, 128> pcm{};
    pcm.fill(0.8f);
    assert(mastering.Process(pcm.data(), 64));

    const auto path = std::filesystem::temp_directory_path() / "gplatform_audio_mix_test.wav";
    AudioWaveFileWriter writer;
    assert(writer.Begin(path.string(), 48000, 1, AudioWaveFileWriter::Encoding::Pcm24));
    assert(writer.Write(pcm.data(), 1));
    assert(writer.Finalize());
    std::ifstream file(path, std::ios::binary);
    char riff[4]{};
    file.read(riff, 4);
    assert(riff[0] == 'R' && riff[1] == 'I' && riff[2] == 'F' && riff[3] == 'F');
    std::uint32_t riffSize = 0, dataSize = 0;
    file.seekg(4);
    file.read(reinterpret_cast<char*>(&riffSize), 4);
    file.seekg(40);
    file.read(reinterpret_cast<char*>(&dataSize), 4);
    assert(riffSize == 40 && dataSize == 3);
    file.close();
    assert(std::filesystem::file_size(path) == 48);
    std::filesystem::remove(path);

    VerifySendTapPointsAndAuxReturns();
    VerifyBusToBusRoutingAndFloatingPointHeadroom();
    return 0;
}
