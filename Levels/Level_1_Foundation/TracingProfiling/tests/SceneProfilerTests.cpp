#include "GPlatform/Scene/SceneProfiler.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Input/InputSystem.hpp"
#include <cstdlib>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Scene;
    Scene scene;
    scene.id = "scene-profile-test";
    const auto first = scene.world.CreateEntity("Player");
    scene.world.AddComponent<ModelComponent>(first, ModelComponent{"model.player"});
    scene.world.AddComponent<MaterialComponent>(first, MaterialComponent{"material.player"});
    scene.world.AddComponent<TextureComponent>(first, TextureComponent{"texture.player"});
    AudioSourceComponent audio;
    audio.sources.push_back(AudioSourceSettings{"voice", "Voice", "audio.voice"});
    scene.world.AddComponent<AudioSourceComponent>(first, audio);
    (void)scene.world.CreateEntity("Environment");

    SceneProfiler profiler(4, 16.0);
    profiler.RecordPhase(scene.id, "Update", 2.5);
    profiler.RecordPhase(scene.id, "Update", 3.5);
    profiler.RecordFrame(scene, 10.0);
    profiler.RecordFrame(scene, 20.0);
    const auto snapshot = profiler.Snapshot(scene.id);
    Require(snapshot.history.size() == 2);
    Require(snapshot.latest.entityCount == 2);
    Require(snapshot.latest.modelReferenceCount == 1);
    Require(snapshot.latest.materialReferenceCount == 1);
    Require(snapshot.latest.textureReferenceCount == 1);
    Require(snapshot.latest.audioSourceCount == 1);
    Require(snapshot.latest.estimatedCpuBytes > 0);
    Require(snapshot.latest.overBudget);
    Require(snapshot.alerts.size() == 1);
    Require(snapshot.phaseAverageMilliseconds.at("Update") == 3.0);
    profiler.ForgetScene(scene.id);
    Require(profiler.TrackedScenes().empty());

    SceneManager manager;
    Scene& managed = manager.NewScene(L"Managed scene");
    const auto entity = managed.world.CreateEntity("Runtime entity");
    SystemScheduler scheduler;
    (void)scheduler.RegisterSystem("Movement", 0, [](World&, float) {});
    manager.AttachSceneScheduler(managed.id, scheduler);
    GPlatform::Input::InputSystem input;
    scheduler.Update(managed.world, 1.0f / 60.0f, input);
    manager.RecordSceneFrame(managed, 8.0);
    const auto integrated = manager.GetSceneProfiler().Snapshot(managed.id);
    Require(integrated.latest.entityCount == 1);
    Require(integrated.phaseLastMilliseconds.count("Movement") == 1);
    (void)entity;
    return EXIT_SUCCESS;
}
