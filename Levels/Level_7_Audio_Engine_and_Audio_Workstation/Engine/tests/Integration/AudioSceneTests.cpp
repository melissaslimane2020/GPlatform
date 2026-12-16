#include "GPlatform/Scene/SceneSerializer.hpp"

#include <cassert>
#include <cmath>
#include <filesystem>

int main()
{
    using namespace GPlatform::Scene;

    Scene source;
    const EntityId dog = source.world.CreateEntity("Dog");
    AudioSourceComponent audio;
    AudioSourceSettings bark;
    bark.sourceId = "bark-main";
    bark.assetGuid = "asset-audio-dog-bark";
    bark.bus = "Characters";
    bark.volume = 0.8f;
    bark.pitch = 1.1f;
    bark.looping = false;
    bark.spatialized = true;
    bark.localPosition = {0.0f, 0.4f, 0.2f};
    bark.minDistance = 1.5f;
    bark.maxDistance = 24.0f;
    audio.sources.push_back(bark);
    AudioSourceSettings breathing;
    breathing.sourceId = "breathing";
    breathing.displayName = "Breathing";
    breathing.assetGuid = "asset-audio-dog-breath";
    breathing.bus = "Characters";
    breathing.volume = 0.35f;
    breathing.pitch = 0.95f;
    breathing.looping = true;
    breathing.stream = true;
    breathing.spatialized = true;
    breathing.spatialBlend = 1.0f;
    breathing.localPosition = {0.0f, 0.3f, 0.0f};
    breathing.minDistance = 0.5f;
    breathing.maxDistance = 8.0f;
    audio.sources.push_back(breathing);
    source.world.AddComponent<AudioSourceComponent>(dog, std::move(audio));

    const auto path = std::filesystem::temp_directory_path() / "gplatform-audio-scene-test.gscene";
    assert(SceneSerializer::Save(source, path));

    Scene restored;
    assert(SceneSerializer::Load(restored, path));
    const auto* restoredDog = restored.world.GetComponent<AudioSourceComponent>(dog);
    assert(restoredDog != nullptr);
    assert(restoredDog->sources.size() == 2);
    assert(restoredDog->sources[0].sourceId == "bark-main");
    assert(restoredDog->sources[0].assetGuid == "asset-audio-dog-bark");
    assert(restoredDog->sources[0].bus == "Characters");
    assert(std::abs(restoredDog->sources[0].volume - 0.8f) < 0.0001f);
    assert(restoredDog->sources[0].spatialized);
    assert(restoredDog->sources[1].looping);
    std::error_code error;
    std::filesystem::remove(path, error);
    return 0;
}
