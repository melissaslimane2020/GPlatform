#include "AudioSubsystemAdapter.hpp"
#include "GPlatform/DependencyGraph/Graph.hpp"

#include <cassert>
#include <cstdint>
#include <string>

int main()
{
    using namespace GPlatform;

    Audio::AudioEngine engine;
    Audio::AudioEngineConfig config{};
    config.noDevice = true;
    assert(engine.Initialize(config));

    const auto effectsBus = engine.CreateBus({"IntegrationEffects", "Master", 0.75f});
    assert(effectsBus != 0);
    const auto uiBus = engine.CreateBus({"IntegrationUI", "IntegrationEffects", 0.5f});
    assert(uiBus != 0);

    DependencyGraph::SnapshotStore graph;
    auto published = Subsystems::Integrations::AudioSubsystemAdapter::Publish(graph, engine);
    assert(published);

    const auto engineId = "audio/engine/" + std::to_string(engine.GetId());
    const auto* engineNode = published.Value()->FindNode(engineId);
    assert(engineNode != nullptr);
    assert(engineNode->kind == "audio-engine");
    assert(engineNode->properties.at("initialized") == "true");
    assert(engineNode->properties.at("sample_rate") == std::to_string(engine.GetSampleRate()));
    assert(engineNode->properties.at("channels") == std::to_string(engine.GetChannels()));
    assert(engineNode->properties.contains("memory_budget_bytes"));
    assert(engineNode->properties.contains("committed_bytes"));
    assert(engineNode->properties.contains("within_memory_budget"));

    const auto* effectsNode = published.Value()->FindNode("audio/bus/IntegrationEffects");
    const auto* uiNode = published.Value()->FindNode("audio/bus/IntegrationUI");
    assert(effectsNode != nullptr && effectsNode->kind == "audio-bus");
    assert(uiNode != nullptr && uiNode->kind == "audio-bus");
    assert(effectsNode->properties.at("parent") == "Master");
    assert(uiNode->properties.at("parent") == "IntegrationEffects");

    assert(published.Value()->FindEdge(engineId + ".contains.IntegrationEffects") != nullptr);
    assert(published.Value()->FindEdge(engineId + ".contains.IntegrationUI") != nullptr);
    assert(published.Value()->FindEdge(
        "audio/bus/IntegrationEffects.contains.IntegrationUI") != nullptr);

    // Re-publishing the same engine is an update, not a duplicate-node failure.
    auto republished = Subsystems::Integrations::AudioSubsystemAdapter::Publish(graph, engine);
    assert(republished);
    assert(republished.Value()->Revision() > published.Value()->Revision());
    assert(republished.Value()->FindNode(engineId) != nullptr);
    assert(republished.Value()->FindNode("audio/bus/IntegrationUI") != nullptr);

    engine.Shutdown();
    return 0;
}
