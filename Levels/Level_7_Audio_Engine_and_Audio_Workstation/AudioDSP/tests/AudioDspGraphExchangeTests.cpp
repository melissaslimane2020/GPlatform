#include "GPlatform/AudioDSP/AudioDspGraphExchange.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <memory>
#include <span>

using GPlatform::Audio::AudioDspChain;
using GPlatform::Audio::AudioDspGraphExchange;
using GPlatform::Audio::PreparedAudioDspGraph;

static std::unique_ptr<PreparedAudioDspGraph> MakeGraph(float gainDb = 0.0f) {
    AudioDspChain::EffectConfig effect{};
    effect.type = AudioDspChain::EffectType::ParametricEq;
    effect.frequencyHz = 1000.0f;
    effect.gainDb = gainDb;
    const std::array<AudioDspChain::EffectConfig, 1> effects{effect};
    return PreparedAudioDspGraph::Create(48000, 2, effects);
}

int main() {
    AudioDspGraphExchange exchange(48000, 2);

    // Initial publication is adopted without a fade and ownership transfers.
    auto initial = MakeGraph();
    assert(initial);
    assert(exchange.Publish(initial));
    assert(!initial);
    std::array<float, 2 * AudioDspGraphExchange::CrossfadeFrames> pcm{};
    pcm.fill(0.1f);
    exchange.Process(pcm.data(), 1);
    assert(!exchange.HasPendingGraph());

    // A replacement is processed alongside the old graph and crossfaded.
    auto replacement = MakeGraph(-6.0f);
    assert(replacement);
    assert(exchange.Publish(replacement));
    assert(!replacement);
    auto occupiedSlot = MakeGraph(-9.0f);
    assert(occupiedSlot);
    assert(!exchange.Publish(occupiedSlot)); // occupied-slot backpressure
    assert(occupiedSlot); // failed publication retains caller ownership
    exchange.Process(pcm.data(), AudioDspGraphExchange::CrossfadeFrames);
    assert(exchange.RetiredCount() == 1);
    assert(exchange.CollectRetired() == 1);
    assert(exchange.RetiredCount() == 0);

    // The bounded retire queue applies backpressure instead of deleting an
    // old graph on the callback or overwriting an uncollected pointer.
    for (std::size_t i = 0; i < AudioDspGraphExchange::RetiredCapacity; ++i) {
        auto next = MakeGraph(-3.0f - static_cast<float>(i));
        assert(next && exchange.Publish(next));
        exchange.Process(pcm.data(), AudioDspGraphExchange::CrossfadeFrames);
    }
    assert(exchange.RetiredCount() == AudioDspGraphExchange::RetiredCapacity);

    auto blocked = MakeGraph(-12.0f);
    assert(blocked && exchange.Publish(blocked));
    auto rejected = MakeGraph(-18.0f);
    assert(rejected);
    assert(!exchange.Publish(rejected));
    assert(rejected); // failed publication retains caller ownership
    exchange.Process(pcm.data(), AudioDspGraphExchange::CrossfadeFrames);
    assert(exchange.HasPendingGraph()); // retire queue full: transition is deferred
    assert(exchange.CollectRetired() == AudioDspGraphExchange::RetiredCapacity);
    exchange.Process(pcm.data(), AudioDspGraphExchange::CrossfadeFrames);
    assert(!exchange.HasPendingGraph());
    assert(exchange.RetiredCount() == 1);
    assert(exchange.CollectRetired() == 1);

    // Format mismatches are rejected before ownership transfer.
    auto wrongFormat = PreparedAudioDspGraph::Create(44100, 2,
        std::span<const AudioDspChain::EffectConfig>{});
    assert(wrongFormat);
    assert(!exchange.Publish(wrongFormat));
    assert(wrongFormat);

    return 0;
}
