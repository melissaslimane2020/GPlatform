#include <GPlatform/Audio/AudioMixingGraphExchange.hpp>
#include <array>
#include <cassert>
#include <cmath>
using namespace GPlatform::Audio;
static std::unique_ptr<PreparedAudioMixingGraph> MakeGraph(float gain = 1.0f) {
    using Kind = AudioMixingGraph::Kind;
    const std::array<AudioMixingGraph::Bus, 2> buses{{
        {1, Kind::Track, gain, 0.0f, false, false}, {2, Kind::Master}
    }};
    const std::array<AudioMixingGraph::Send, 1> sends{{
        {1, 2, 1.0f, AudioMixingGraph::Tap::PostFader, true}
    }};
    return PreparedAudioMixingGraph::Create(buses, sends);
}
int main() {
    using Kind = AudioMixingGraph::Kind;
    auto initial = MakeGraph();
    assert(initial);
    const std::array<AudioMixingGraph::Bus, 4> cycleBuses{{
        {10, Kind::Group}, {11, Kind::AuxReturn},
        {12, Kind::AuxReturn}, {13, Kind::Master}
    }};
    const std::array<AudioMixingGraph::Send, 4> cycleSends{{
        {10, 11, 1.0f}, {11, 12, 1.0f}, {12, 10, 1.0f}, {12, 13, 1.0f}
    }};
    assert(!PreparedAudioMixingGraph::Create(cycleBuses, cycleSends));
    const std::array<AudioMixingGraph::Bus, 3> sidechainBuses{{
        {20, Kind::Track}, {21, Kind::Track}, {22, Kind::Master}
    }};
    const std::array<AudioMixingGraph::Send, 2> sidechainSends{{
        {20, 22, 1.0f}, {21, 22, 1.0f}
    }};
    const std::array<AudioMixingSidechainBinding, 2> sidechains{{
        {20, {21}}, {21, {20}}
    }};
    assert(!PreparedAudioMixingGraph::Create(sidechainBuses, sidechainSends, sidechains));
    AudioMixingGraphExchange exchange;
    assert(exchange.Publish(initial));
    assert(!initial);
    auto occupied = MakeGraph(0.5f);
    assert(occupied && !exchange.Publish(occupied));
    assert(occupied);
    std::array<float, 8> source{}, master{};
    source.fill(0.5f);
    std::array<float*, 2> buffers{{source.data(), master.data()}};
    assert(exchange.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
    assert(std::abs(master[0] - 0.5f) < 0.0001f);
    assert(exchange.Publish(occupied));
    assert(!occupied);
    source.fill(0.5f); master.fill(0.0f);
    assert(exchange.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
    assert(std::abs(master[0] - 0.25f) < 0.0001f);
    assert(exchange.RetiredCount() == 1);
    assert(exchange.CollectRetired() == 1);
    assert(exchange.RetiredCount() == 0);
    assert(!exchange.HasPendingGraph());
    // A saturated retire queue defers adoption instead of deleting an old
    // graph on the callback or overwriting an uncollected pointer.
    AudioMixingGraphExchange pressure;
    auto active = MakeGraph();
    assert(active && pressure.Publish(active));
    source.fill(0.5f); master.fill(0.0f);
    assert(pressure.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
    for (std::size_t i = 0; i < AudioMixingGraphExchange::RetiredCapacity; ++i) {
        auto next = MakeGraph(0.9f - static_cast<float>(i) * 0.05f);
        assert(next && pressure.Publish(next));
        source.fill(0.5f); master.fill(0.0f);
        assert(pressure.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
        assert(pressure.RetiredCount() == i + 1);
    }
    auto deferred = MakeGraph(0.25f);
    assert(deferred && pressure.Publish(deferred));
    source.fill(0.5f); master.fill(0.0f);
    assert(pressure.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
    assert(pressure.HasPendingGraph());
    assert(pressure.RetiredCount() == AudioMixingGraphExchange::RetiredCapacity);
    assert(pressure.CollectRetired() == AudioMixingGraphExchange::RetiredCapacity);
    source.fill(0.5f); master.fill(0.0f);
    assert(pressure.ProcessBlock(buffers.data(), buffers.size(), 4, 2, 48000));
    assert(!pressure.HasPendingGraph());
    assert(pressure.RetiredCount() == 1);
    assert(pressure.CollectRetired() == 1);
    assert(!exchange.ProcessBlock(nullptr, 0, 4, 2, 48000));
    return 0;
}
