#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <algorithm>
#include <cassert>
#include <string>

namespace
{
    const GPlatform::Scene::AudioSourceSettings* ResolveUniqueSource(
        const GPlatform::Scene::World& world,
        GPlatform::Scene::EntityHandle object,
        const std::string& sourceId)
    {
        using namespace GPlatform::Scene;
        if (!world.IsAlive(object) || sourceId.empty()) return nullptr;
        const auto* audio = world.GetComponent<AudioSourceComponent>(object.id);
        if (!audio) return nullptr;
        const auto first = std::find_if(audio->sources.begin(), audio->sources.end(),
            [&](const AudioSourceSettings& source) { return source.sourceId == sourceId; });
        if (first == audio->sources.end()) return nullptr;
        if (std::count_if(audio->sources.begin(), audio->sources.end(),
            [&](const AudioSourceSettings& source) { return source.sourceId == sourceId; }) != 1)
            return nullptr;
        return &*first;
    }
}

int main()
{
    using namespace GPlatform::Scene;

    World world;
    const EntityId first = world.CreateEntity("Duplicate Name");
    const EntityId second = world.CreateEntity("Duplicate Name");
    const EntityHandle firstHandle = world.GetHandle(first);
    const EntityHandle secondHandle = world.GetHandle(second);

    assert(first != second);
    assert(firstHandle && secondHandle && firstHandle != secondHandle);
    assert(world.IsAlive(firstHandle) && world.IsAlive(secondHandle));

    AudioSourceComponent firstAudio;
    firstAudio.sources.push_back(AudioSourceSettings{.sourceId = "music", .assetGuid = "asset-a"});
    firstAudio.sources.push_back(AudioSourceSettings{.sourceId = "ambience", .assetGuid = "asset-b"});
    world.AddComponent<AudioSourceComponent>(first, firstAudio);

    AudioSourceComponent secondAudio;
    secondAudio.sources.push_back(AudioSourceSettings{.sourceId = "music", .assetGuid = "asset-c"});
    world.AddComponent<AudioSourceComponent>(second, secondAudio);

    const auto* firstMusic = ResolveUniqueSource(world, firstHandle, "music");
    const auto* secondMusic = ResolveUniqueSource(world, secondHandle, "music");
    assert(firstMusic && secondMusic);
    assert(firstMusic->assetGuid == "asset-a");
    assert(secondMusic->assetGuid == "asset-c");
    assert(ResolveUniqueSource(world, firstHandle, "ambience")->assetGuid == "asset-b");
    assert(ResolveUniqueSource(world, firstHandle, "missing") == nullptr);

    // A display-name change must not change the identity of the edit target.
    world.FindEntity(first)->name = "Renamed";
    assert(world.IsAlive(firstHandle));
    assert(ResolveUniqueSource(world, firstHandle, "music")->assetGuid == "asset-a");

    // Reusing a serialized entity ID after deletion must not revive an old edit target.
    assert(world.DestroyEntity(first));
    assert(!world.IsAlive(firstHandle));
    const EntityId replacement = world.CreateEntity("Duplicate Name", first);
    assert(replacement == first);
    const EntityHandle replacementHandle = world.GetHandle(replacement);
    assert(replacementHandle && replacementHandle != firstHandle);
    assert(!ResolveUniqueSource(world, firstHandle, "music"));
    assert(world.IsAlive(secondHandle));
    assert(ResolveUniqueSource(world, secondHandle, "music")->assetGuid == "asset-c");

    // Ambiguous source IDs are rejected instead of resolving by list position.
    AudioSourceComponent ambiguous;
    ambiguous.sources.push_back(AudioSourceSettings{.sourceId = "duplicate", .assetGuid = "one"});
    ambiguous.sources.push_back(AudioSourceSettings{.sourceId = "duplicate", .assetGuid = "two"});
    world.AddComponent<AudioSourceComponent>(second, ambiguous);
    assert(ResolveUniqueSource(world, secondHandle, "duplicate") == nullptr);

    World otherWorld;
    const EntityId otherEntity = otherWorld.CreateEntity("Duplicate Name", second);
    (void)otherEntity;
    assert(!otherWorld.IsAlive(secondHandle));

    SceneManager scenes;
    Scene& liveScene = scenes.NewScene(L"Sandbox Source");
    const std::string stableSceneId = liveScene.id;
    const EntityId liveEntity = liveScene.world.CreateEntity("Protected Entity");
    liveScene.world.AddComponent<TransformComponent>(liveEntity, TransformComponent{});
    const auto liveWorldId = liveScene.world.GetWorldId();

    std::string sandboxError;
    assert(scenes.BeginEditorSandbox(&sandboxError));
    Scene* sandbox = scenes.GetEditorSandbox();
    assert(sandbox && sandbox->world.GetWorldId() != liveWorldId);
    assert(sandbox->name == liveScene.name);
    assert(sandbox->world.EntityCount() == 1);
    EntityId sandboxEntity = sandbox->world.GetEntities().front().id;
    auto* sandboxTransform = sandbox->world.GetComponent<TransformComponent>(sandboxEntity);
    assert(sandboxTransform);
    sandboxTransform->position[0] = 17.0f;
    sandbox->world.CreateEntity("Sandbox Only");
    assert(liveScene.world.EntityCount() == 1);
    assert(liveScene.world.GetComponent<TransformComponent>(liveEntity)->position[0] == 0.0f);

    assert(scenes.DiscardEditorSandbox());
    assert(!scenes.HasEditorSandbox());
    assert(scenes.GetCurrentScene()->world.EntityCount() == 1);

    // A concurrent mutation of the source invalidates the sandbox commit.
    assert(scenes.BeginEditorSandbox(&sandboxError));
    liveScene.world.CreateEntity("Concurrent Source Mutation");
    assert(scenes.GetEditorSandbox() == nullptr);
    assert(!scenes.CommitEditorSandbox(&sandboxError));
    assert(scenes.DiscardEditorSandbox());

    assert(scenes.BeginEditorSandbox(&sandboxError));
    sandbox = scenes.GetEditorSandbox();
    assert(sandbox && sandbox->world.EntityCount() == 2);
    sandboxEntity = sandbox->world.GetEntities().front().id;
    sandboxTransform = sandbox->world.GetComponent<TransformComponent>(sandboxEntity);
    assert(sandboxTransform);
    sandboxTransform->position[0] = 9.0f;
    assert(scenes.CommitEditorSandbox(&sandboxError));
    assert(!scenes.HasEditorSandbox());
    assert(scenes.GetCurrentScene()->id == stableSceneId);
    assert(scenes.GetCurrentScene()->name == L"Sandbox Source");
    const EntityId committedEntity = scenes.GetCurrentScene()->world.GetEntities().front().id;
    assert(scenes.GetCurrentScene()->world.GetComponent<TransformComponent>(
        committedEntity)->position[0] == 9.0f);
    assert(scenes.GetCurrentScene()->world.EntityCount() == 2);
    return 0;
}
