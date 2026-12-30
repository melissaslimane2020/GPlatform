#include "GPlatform/Runtime/Internal/GameRuntime.hpp"
#include "GPlatform/Audio/AudioPreviewController.hpp"
#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Transform/TransformSystem.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
    void WriteU16(std::ofstream& out, std::uint16_t value)
    {
        out.put(static_cast<char>(value & 0xff));
        out.put(static_cast<char>((value >> 8) & 0xff));
    }

    void WriteU32(std::ofstream& out, std::uint32_t value)
    {
        out.put(static_cast<char>(value & 0xff));
        out.put(static_cast<char>((value >> 8) & 0xff));
        out.put(static_cast<char>((value >> 16) & 0xff));
        out.put(static_cast<char>((value >> 24) & 0xff));
    }

    void WriteFixtureWave(const std::filesystem::path& path)
    {
        constexpr std::uint32_t sampleRate = 48000;
        constexpr std::uint16_t channels = 1;
        constexpr std::uint16_t bitsPerSample = 16;
        constexpr std::uint32_t frames = 4800;
        constexpr std::uint32_t dataBytes = frames * channels * (bitsPerSample / 8);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        assert(out);
        out.write("RIFF", 4); WriteU32(out, 36 + dataBytes);
        out.write("WAVEfmt ", 8); WriteU32(out, 16);
        WriteU16(out, 1); WriteU16(out, channels);
        WriteU32(out, sampleRate);
        WriteU32(out, sampleRate * channels * (bitsPerSample / 8));
        WriteU16(out, channels * (bitsPerSample / 8)); WriteU16(out, bitsPerSample);
        out.write("data", 4); WriteU32(out, dataBytes);
        for (std::uint32_t i = 0; i < frames; ++i)
            WriteU16(out, static_cast<std::uint16_t>(static_cast<std::int16_t>(
                std::sin(static_cast<double>(i) * 0.08) * 3000.0)));
        out.flush();
        assert(out);
    }
}

int main()
{
    using namespace GPlatform;
    const auto root = std::filesystem::temp_directory_path() / "gplatform-runtime-audio-source-test";
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);

    Project::ProjectManager project;
    const auto manifestPath = root / "RuntimeAudio.gproj";
    assert(project.Create(manifestPath, L"Runtime Audio Test"));
    WriteFixtureWave(root / "Assets" / "loop.wav");

    Project::AssetRegistry assets;
    assert(assets.Scan(root, L"Assets"));
    const auto* audioAsset = assets.FindByPath(std::filesystem::path("Assets") / "loop.wav");
    assert(audioAsset && audioAsset->type == Project::AssetType::Audio);

    Scene::Scene scene;
    scene.id = "runtime-audio-scene";
    const auto parentEntity = scene.world.CreateEntity("Audio Parent");
    Transform::TransformSystem sceneTransforms(scene.world);
    assert(sceneTransforms.Ensure(parentEntity));
    auto* parentTransform = scene.world.GetComponent<Transform::TransformComponent>(parentEntity);
    assert(parentTransform);
    parentTransform->position[0] = 5.0f;
    const auto entity = scene.world.CreateEntity("Audio Owner");
    assert(sceneTransforms.Ensure(entity));
    auto* childTransform = scene.world.GetComponent<Transform::TransformComponent>(entity);
    assert(childTransform);
    childTransform->position[0] = 2.0f;
    assert(scene.world.SetParent(entity, parentEntity));
    Transform::WorldTransform initialWorldTransform;
    assert(sceneTransforms.GetWorld(entity, initialWorldTransform));
    assert(std::abs(initialWorldTransform.matrix[3] - 7.0f) < 0.0001f);
    Scene::AudioSourceComponent component;
    Scene::AudioSourceSettings source;
    source.sourceId = "ambient-loop";
    source.displayName = "Main Ambience";
    source.assetGuid = audioAsset->id;
    source.bus = "Master";
    source.pitch = 1.25f;
    source.looping = true;
    source.stream = true;
    source.spatialized = true;
    source.localPosition = {0.0f, 1.0f, 0.0f};
    source.minDistance = 2.5f;
    source.maxDistance = 42.0f;
    source.dopplerFactor = 0.75f;
    source.priority = 0.8f;
    source.playOnAwake = true;
    component.sources.push_back(source);
    Scene::AudioSourceSettings secondSource = source;
    secondSource.sourceId = "secondary-loop";
    secondSource.volume = 0.25f;
    secondSource.playOnAwake = false;
    component.sources.push_back(secondSource);
    scene.world.AddComponent<Scene::AudioSourceComponent>(entity, std::move(component));
    const auto secondEntity = scene.world.CreateEntity("Second Audio Owner");
    Scene::AudioSourceComponent secondComponent;
    Scene::AudioSourceSettings independent = source;
    independent.sourceId = "ambient-loop";
    independent.volume = 0.6f;
    secondComponent.sources.push_back(independent);
    scene.world.AddComponent<Scene::AudioSourceComponent>(secondEntity, std::move(secondComponent));
    const auto scenePath = root / "Scenes" / "Main.gscene";
    assert(Scene::SceneSerializer::Save(scene, scenePath));
    Scene::Scene reloadedScene;
    assert(Scene::SceneSerializer::Load(reloadedScene, scenePath));
    assert(reloadedScene.world.GetParent(entity) == parentEntity);
    Transform::TransformSystem reloadedTransforms(reloadedScene.world);
    assert(reloadedTransforms.Ensure(parentEntity));
    assert(reloadedTransforms.Ensure(entity));
    Transform::WorldTransform reloadedWorldTransform;
    assert(reloadedTransforms.GetWorld(entity, reloadedWorldTransform));
    assert(std::abs(reloadedWorldTransform.matrix[3] - 7.0f) < 0.0001f);
    const auto* reloadedAudio = reloadedScene.world.GetComponent<Scene::AudioSourceComponent>(entity);
    assert(reloadedAudio && reloadedAudio->sources.size() == 2);
    assert(reloadedAudio->sources[0].sourceId == "ambient-loop");
    assert(reloadedAudio->sources[0].displayName == "Main Ambience");
    assert(std::abs(reloadedAudio->sources[0].dopplerFactor - 0.75f) < 0.0001f);
    assert(std::abs(reloadedAudio->sources[0].priority - 0.8f) < 0.0001f);
    assert(reloadedAudio->sources[0].playOnAwake);
    assert(std::abs(reloadedAudio->sources[0].spatialBlend - 0.65f) < 0.0001f);
    assert(reloadedAudio->sources[0].assetGuid == audioAsset->id);
    assert(reloadedAudio->sources[0].bus == "Master");
    assert(std::abs(reloadedAudio->sources[0].volume - 1.0f) < 0.0001f);
    assert(std::abs(reloadedAudio->sources[0].pitch - 1.25f) < 0.0001f);
    assert(reloadedAudio->sources[0].looping && reloadedAudio->sources[0].stream && reloadedAudio->sources[0].spatialized);
    assert(reloadedAudio->sources[0].localPosition[0] == 0.0f);
    assert(reloadedAudio->sources[0].localPosition[1] == 1.0f);
    assert(reloadedAudio->sources[0].localPosition[2] == 0.0f);
    assert(reloadedAudio->sources[1].displayName == "Main Ambience");
    assert(std::abs(reloadedAudio->sources[0].minDistance - 2.5f) < 0.0001f);
    assert(std::abs(reloadedAudio->sources[0].maxDistance - 42.0f) < 0.0001f);
    assert(reloadedAudio->sources[1].sourceId == "secondary-loop");
    assert(std::abs(reloadedAudio->sources[1].volume - 0.25f) < 0.0001f);
    assert(!reloadedAudio->sources[1].playOnAwake);
    assert(std::abs(reloadedAudio->sources[1].spatialBlend - 0.65f) < 0.0001f);

    // Version 6 stored only a boolean spatialized flag. Loading it must map
    // that legacy choice to an equivalent endpoint in the continuous blend.
    const auto legacyScenePath = root / "Scenes" / "LegacyV6.gscene";
    {
        std::ofstream legacy(legacyScenePath, std::ios::binary | std::ios::trunc);
        assert(legacy);
        legacy << "GPLATFORM_SCENE 6\n"
               << "SCENE \"legacy\" \"Legacy V6\"\n"
               << "ENTITY 99 1 \"Legacy Audio\"\n"
               << "AUDIO_SOURCE 99 \"legacy-source\" \"legacy-asset\" \"Master\" "
               << "0.75 1.0 1 0 1 0 0 0 1 100 \"Legacy source\" 1.0 0.5 1\n";
    }
    Scene::Scene legacyScene;
    assert(Scene::SceneSerializer::Load(legacyScene, legacyScenePath));
    const auto* legacyAudio = legacyScene.world.GetComponent<Scene::AudioSourceComponent>(99);
    assert(legacyAudio && legacyAudio->sources.size() == 1);
    assert(std::abs(legacyAudio->sources[0].spatialBlend - 1.0f) < 0.0001f);
    assert(legacyAudio->sources[0].playOnAwake);
    const auto legacyV5Path = root / "Scenes" / "LegacyV5.gscene";
    {
        std::ofstream legacy(legacyV5Path, std::ios::binary | std::ios::trunc);
        assert(legacy);
        legacy << "GPLATFORM_SCENE 5\n"
               << "SCENE \"legacy-v5\" \"Legacy V5\"\n"
               << "ENTITY 100 1 \"Legacy 2D Audio\"\n"
               << "AUDIO_SOURCE 100 \"legacy-2d\" \"legacy-asset\" \"Master\" "
               << "0.5 1.0 0 0 0 0 0 0 1 50\n";
    }
    Scene::Scene legacyV5Scene;
    assert(Scene::SceneSerializer::Load(legacyV5Scene, legacyV5Path));
    const auto* legacyV5Audio = legacyV5Scene.world.GetComponent<Scene::AudioSourceComponent>(100);
    assert(legacyV5Audio && legacyV5Audio->sources.size() == 1);
    assert(std::abs(legacyV5Audio->sources[0].spatialBlend) < 0.0001f);
    assert(legacyV5Audio->sources[0].playOnAwake);

    Runtime::GameRuntime runtime;
    assert(runtime.Initialize());
    Audio::AudioEngineConfig audioConfig;
    audioConfig.noDevice = true;
    assert(runtime.SetAudioEngineConfig(audioConfig));
    assert(runtime.LoadProject(manifestPath));

    Input::InputSystem input;
    assert(runtime.Start(input));
    assert(runtime.GetRuntimeAudioSourceCount() == 3);
    assert(runtime.GetRuntimeAudioPlayingCount() == 2);

    Runtime::RuntimeAudioPlaybackState primaryState{}, secondaryState{}, otherEntityState{};
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.valid && primaryState.playing && !primaryState.paused);
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "secondary-loop", secondaryState));
    assert(secondaryState.valid && !secondaryState.playing && secondaryState.paused);
    assert(runtime.ControlRuntimeAudioSource(entity, "secondary-loop", Runtime::RuntimeAudioTransportCommand::Play));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "secondary-loop", secondaryState));
    assert(secondaryState.playing && !secondaryState.paused);
    assert(runtime.GetRuntimeAudioSourcePlaybackState(secondEntity, "ambient-loop", otherEntityState));
    assert(otherEntityState.valid && otherEntityState.playing);

    assert(runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Pause));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.paused && !primaryState.playing);
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "secondary-loop", secondaryState));
    assert(secondaryState.playing && !secondaryState.paused);
    assert(runtime.GetRuntimeAudioSourcePlaybackState(secondEntity, "ambient-loop", otherEntityState));
    assert(otherEntityState.playing && !otherEntityState.paused);
    assert(runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Resume));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.playing && !primaryState.paused);

    assert(runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Stop));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.valid && !primaryState.playing && !primaryState.paused && primaryState.cursorFrames == 0);
    assert(!runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Resume));
    assert(runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Play));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.playing);
    assert(runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Restart));
    assert(runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    assert(primaryState.playing && primaryState.cursorFrames == 0);
    assert(!runtime.ControlRuntimeAudioSource(entity, "missing-source", Runtime::RuntimeAudioTransportCommand::Stop));
    assert(!runtime.GetRuntimeAudioSourcePlaybackState(entity, "missing-source", primaryState));

    // Exercise the actual spatial voice controls against the headless backend.
    Audio::AudioPlaybackOptions spatialProbeOptions;
    spatialProbeOptions.spatialized = true;
    spatialProbeOptions.spatialBlend = 0.5f;
    spatialProbeOptions.dopplerFactor = 0.5f;
    spatialProbeOptions.priority = 0.7f;
    auto spatialProbe = runtime.Audio().PlayFile(root / "Assets" / "loop.wav", spatialProbeOptions);
    assert(static_cast<bool>(spatialProbe));
    assert(spatialProbe.SetSpatialBlend(0.0f));
    assert(spatialProbe.SetSpatialBlend(0.5f));
    assert(spatialProbe.SetSpatialBlend(1.0f));
    assert(!spatialProbe.SetSpatialBlend(-0.01f));
    assert(!spatialProbe.SetSpatialBlend(1.01f));
    assert(spatialProbe.SetDirection({1.0f, 0.0f, 0.0f}));
    assert(spatialProbe.SetVelocity({2.0f, 0.0f, 0.0f}));
    (void)runtime.Tick(1.0 / 60.0, [](double) {});
    assert(runtime.GetRuntimeAudioSourceCount() == 3); // A frame update must not create duplicate voices.
    std::array<float, 3> audioPosition{}, audioDirection{}, audioVelocity{};
    assert(runtime.GetRuntimeAudioSpatialState(entity, "ambient-loop",
        audioPosition, audioDirection, audioVelocity));
    assert(std::abs(audioPosition[0] - 7.0f) < 0.0001f);
    assert(std::abs(audioPosition[1] - 1.0f) < 0.0001f);
    assert(std::abs(audioPosition[2]) < 0.0001f);

    auto* runtimeScene = runtime.GetRuntimeScene();
    assert(runtimeScene);
    Transform::TransformSystem runtimeTransforms(runtimeScene->world);
    assert(runtimeTransforms.Ensure(parentEntity));
    assert(runtimeTransforms.Ensure(entity));
    auto* transform = runtimeScene->world.GetComponent<Transform::TransformComponent>(entity);
    assert(transform);
    transform->position[0] = 2.0f;
    auto* runtimeParentTransform = runtimeScene->world.GetComponent<Transform::TransformComponent>(parentEntity);
    assert(runtimeParentTransform);
    runtimeParentTransform->position[0] = 12.0f;
    runtimeParentTransform->rotation[1] = 1.57079632679f;
    runtimeScene->world.NotifyEntityChanged(parentEntity);
    runtimeScene->world.NotifyEntityChanged(entity);
    Transform::WorldTransform movedWorldTransform;
    assert(runtimeTransforms.GetWorld(entity, movedWorldTransform));
    assert(std::abs(movedWorldTransform.matrix[3] - 12.0f) < 0.0001f);
    (void)runtime.Tick(1.0 / 60.0, [](double) {});
    assert(runtime.GetRuntimeAudioSourceCount() == 3);
    assert(runtime.GetRuntimeAudioSpatialState(entity, "ambient-loop",
        audioPosition, audioDirection, audioVelocity));
    assert(std::abs(audioPosition[0] - 12.0f) < 0.0001f);
    assert(std::abs(audioPosition[2] + 2.0f) < 0.001f);
    assert(std::abs(audioDirection[0] + 1.0f) < 0.001f);
    assert(std::abs(audioDirection[2]) < 0.001f);
    assert(audioVelocity[0] > 0.0f);
    assert(runtime.GetRuntimeAudioPlayingCount() == 3);

    assert(runtimeScene->world.DestroyEntity(entity));
    assert(!runtime.ControlRuntimeAudioSource(entity, "ambient-loop", Runtime::RuntimeAudioTransportCommand::Play));
    assert(!runtime.GetRuntimeAudioSourcePlaybackState(entity, "ambient-loop", primaryState));
    (void)runtime.Tick(1.0 / 60.0, [](double) {});
    assert(runtime.GetRuntimeAudioSourceCount() == 1);
    assert(runtime.GetRuntimeAudioPlayingCount() == 1);
    assert(runtimeScene->world.DestroyEntity(secondEntity));
    (void)runtime.Tick(1.0 / 60.0, [](double) {});
    assert(runtime.GetRuntimeAudioSourceCount() == 0);
    runtime.Stop();

    Editor::AudioPreviewController editorPreview;
    Audio::AudioPlaybackOptions previewOptions;
    assert(editorPreview.StartSource(runtime, "preview-owner-a:source-a", audioAsset->id, previewOptions));
    assert(editorPreview.StartSource(runtime, "preview-owner-b:source-b", audioAsset->id, previewOptions));
    Runtime::RuntimeAudioPlaybackState previewA{}, previewB{};
    assert(editorPreview.GetSourcePlaybackState("preview-owner-a:source-a", previewA));
    assert(editorPreview.GetSourcePlaybackState("preview-owner-b:source-b", previewB));
    assert(previewA.valid && previewA.playing && previewB.valid && previewB.playing);
    assert(editorPreview.ControlSource("preview-owner-a:source-a", Runtime::RuntimeAudioTransportCommand::Pause));
    assert(editorPreview.GetSourcePlaybackState("preview-owner-a:source-a", previewA));
    assert(previewA.paused && !previewA.playing);
    assert(editorPreview.GetSourcePlaybackState("preview-owner-b:source-b", previewB));
    assert(previewB.playing && !previewB.paused);
    assert(editorPreview.RemoveSource("preview-owner-a:source-a"));
    assert(!editorPreview.GetSourcePlaybackState("preview-owner-a:source-a", previewA));
    assert(editorPreview.GetSourcePlaybackState("preview-owner-b:source-b", previewB));
    assert(previewB.playing);
    assert(editorPreview.Stop());
    assert(!editorPreview.GetSourcePlaybackState("preview-owner-b:source-b", previewB));

    runtime.Shutdown();

    // The audio engine enforces a real voice budget: higher-priority sources
    // may replace the lowest-priority active voice without exceeding the cap.
    Audio::AudioEngine priorityEngine;
    Audio::AudioEngineConfig priorityConfig;
    priorityConfig.noDevice = true;
    priorityConfig.maxVoices = 1;
    assert(priorityEngine.Initialize(priorityConfig));
    Audio::AudioPlaybackOptions lowPriorityOptions;
    lowPriorityOptions.priority = 0.2f;
    auto lowPriorityVoice = priorityEngine.PlayFile(root / "Assets" / "loop.wav", lowPriorityOptions);
    assert(static_cast<bool>(lowPriorityVoice));
    Audio::AudioPlaybackOptions rejectedOptions;
    rejectedOptions.priority = 0.1f;
    auto rejectedVoice = priorityEngine.PlayFile(root / "Assets" / "loop.wav", rejectedOptions);
    assert(!static_cast<bool>(rejectedVoice));
    Audio::AudioPlaybackOptions highPriorityOptions;
    highPriorityOptions.priority = 0.9f;
    auto highPriorityVoice = priorityEngine.PlayFile(root / "Assets" / "loop.wav", highPriorityOptions);
    assert(static_cast<bool>(highPriorityVoice));
    assert(!static_cast<bool>(lowPriorityVoice));
    priorityEngine.Shutdown();
    std::filesystem::remove_all(root, ignored);
    return 0;
}
