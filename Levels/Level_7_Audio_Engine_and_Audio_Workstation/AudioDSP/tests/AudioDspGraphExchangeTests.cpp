#include "GPlatform/AudioDSP/AudioDspGraphExchange.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <memory>
#include <span>
#include <thread>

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

    // Stress the single-producer/single-callback handoff. Publication and
    // retirement collection stay on the control thread; Process is the only
    // callback-thread operation. The exchange is destroyed only after callback
    // quiescence, matching the production shutdown contract.
    {
        AudioDspGraphExchange concurrent(48000, 2);
        std::atomic<bool> callbackRunning{true};
        std::atomic<std::uint64_t> callbackPasses{0};
        std::thread callback([&] {
            std::array<float, 2> frame{};
            while (callbackRunning.load(std::memory_order_acquire)) {
                frame[0] = 0.1f;
                frame[1] = -0.1f;
                concurrent.Process(frame.data(), 1);
                callbackPasses.fetch_add(1, std::memory_order_relaxed);
            }
        });

        constexpr std::size_t publicationCount = 512;
        std::size_t published = 0;
        for (std::size_t i = 0; i < publicationCount; ++i) {
            auto graph = MakeGraph(-static_cast<float>(i % 18));
            assert(graph);
            while (graph) {
                if (concurrent.Publish(graph)) {
                    ++published;
                    break;
                }
                (void)concurrent.CollectRetired();
                std::this_thread::yield();
            }
            if ((i & 7u) == 0u) (void)concurrent.CollectRetired();
        }

        // Let the callback consume the last pending graph before stopping it.
        while (concurrent.HasPendingGraph()) std::this_thread::yield();
        callbackRunning.store(false, std::memory_order_release);
        callback.join();

        // Finish any in-flight crossfade after callback quiescence, then reclaim
        // every retired graph on the maintenance thread.
        std::array<float, 2 * AudioDspGraphExchange::CrossfadeFrames> finalPcm{};
        concurrent.Process(finalPcm.data(), AudioDspGraphExchange::CrossfadeFrames);
        while (concurrent.CollectRetired() != 0) {}
        assert(published == publicationCount);
        assert(callbackPasses.load(std::memory_order_relaxed) > 0);
        assert(!concurrent.HasPendingGraph());
        assert(concurrent.RetiredCount() == 0);
    }

    return 0;
}
