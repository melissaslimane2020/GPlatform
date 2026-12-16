#include "GPlatform/Scene/SceneInstancingSystem.hpp"
#include "GPlatform/Scene/SceneManager.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace
{
    using namespace GPlatform::Scene;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    EntityId FindByName(const World& world, const std::string& name)
    {
        for (const Entity& entity : world.GetEntities())
            if (entity.name == name) return entity.id;
        return 0;
    }

    Scene BuildSourceScene()
    {
        Scene source;
        source.id = "source-scene";
        source.name = L"Combat Level";

        const EntityId root = source.world.CreateEntity("Root");
        const EntityId player = source.world.CreateEntity("Player");
        const EntityId weapon = source.world.CreateEntity("Weapon");
        const EntityId light = source.world.CreateEntity("Light");

        Require(source.world.SetParent(player, root), "could not parent player");
        Require(source.world.SetParent(weapon, player), "could not parent weapon");
        Require(source.world.SetParent(light, root), "could not parent light");

        source.world.AddComponent<TransformComponent>(root).position[0] = 12.0f;
        source.world.AddComponent<TransformComponent>(player).position[1] = 3.0f;
        source.world.AddComponent<ModelComponent>(player).assetGuid = "soldier-model";
        source.world.AddComponent<MaterialComponent>(player).assetGuid = "soldier-material";
        source.world.AddComponent<AudioSourceComponent>(weapon).sources.push_back(
            AudioSourceSettings{"rifle", "Rifle", "rifle-audio"});
        source.world.FindEntity(light)->enabled = false;
        return source;
    }

    void TestTemplateInstancesAreIndependent()
    {
        Scene source = BuildSourceScene();
        SceneInstancingSystem instancing;
        std::string error;
        Require(instancing.RegisterTemplate("combat-level", source, &error), error.c_str());
        Require(instancing.TemplateCount() == 1, "template was not registered");

        // A registered template is a snapshot, not a live alias to the source.
        const EntityId sourcePlayer = FindByName(source.world, "Player");
        Require(sourcePlayer != 0, "source player lookup failed");
        source.world.FindEntity(sourcePlayer)->name = "Changed source";
        std::string firstId;
        std::string secondId;
        Require(instancing.InstantiateTemplate("combat-level", firstId, &error), error.c_str());
        Require(instancing.InstantiateTemplate("combat-level", secondId, &error), error.c_str());
        Require(firstId != secondId, "instances reused the same identity");

        Scene* first = instancing.GetInstance(firstId);
        Scene* second = instancing.GetInstance(secondId);
        const Scene* savedTemplate = instancing.GetTemplate("combat-level");
        Require(first && second && savedTemplate, "instance or template lookup failed");
        Require(first->world.GetWorldId() != second->world.GetWorldId(),
            "instances share the same ECS world");
        Require(first->id != second->id, "instances share scene identity");
        Require(first->world.EntityCount() == 4 && second->world.EntityCount() == 4,
            "instance entity count is incorrect");

        const EntityId firstPlayer = FindByName(first->world, "Player");
        const EntityId secondPlayer = FindByName(second->world, "Player");
        const EntityId firstRoot = FindByName(first->world, "Root");
        const EntityId firstWeapon = FindByName(first->world, "Weapon");
        const EntityId firstLight = FindByName(first->world, "Light");
        Require(firstPlayer && secondPlayer && firstRoot && firstWeapon && firstLight,
            "cloned entity lookup failed");
        Require(first->world.FindEntity(firstPlayer) &&
            first->world.FindEntity(firstPlayer)->name == "Player",
            "template snapshot was not isolated from later source edits");
        Require(first->world.GetParent(firstWeapon) == firstPlayer,
            "nested parent relationship was not cloned");
        Require(first->world.GetParent(firstLight) == firstRoot,
            "root child relationship was not cloned");
        Require(first->world.GetSiblingIndex(firstLight) == 1,
            "sibling ordering was not cloned");
        Require(!first->world.FindEntity(firstLight)->enabled,
            "entity enabled state was not cloned");

        const auto* firstTransform = first->world.GetComponent<TransformComponent>(firstPlayer);
        const auto* firstModel = first->world.GetComponent<ModelComponent>(firstPlayer);
        const auto* firstMaterial = first->world.GetComponent<MaterialComponent>(firstPlayer);
        Require(firstTransform && firstTransform->position[1] == 3.0f,
            "transform component was not cloned");
        Require(firstModel && firstModel->assetGuid == "soldier-model",
            "model component was not cloned");
        Require(firstMaterial && firstMaterial->assetGuid == "soldier-material",
            "material component was not cloned");
        const auto* audio = first->world.GetComponent<AudioSourceComponent>(firstWeapon);
        Require(audio && audio->sources.size() == 1 &&
            audio->sources.front().assetGuid == "rifle-audio",
            "audio component data was not cloned");

        Require(first->world.UpdateComponent<TransformComponent>(firstPlayer,
            [](TransformComponent& transform) { transform.position[1] = 99.0f; }),
            "could not edit first instance");
        Require(first->world.FindEntity(firstPlayer)->name == "Player",
            "entity lookup unexpectedly changed");
        const EntityId templatePlayer = FindByName(savedTemplate->world, "Player");
        Require(second->world.GetComponent<TransformComponent>(secondPlayer)->position[1] == 3.0f,
            "editing one instance changed another instance");
        Require(savedTemplate->world.GetComponent<TransformComponent>(templatePlayer)->position[1] == 3.0f,
            "editing an instance changed its template");

        Require(instancing.GetInstanceTemplateId(firstId) &&
            *instancing.GetInstanceTemplateId(firstId) == "combat-level",
            "template provenance was not retained");
        Require(instancing.DestroyInstance(firstId), "instance destruction failed");
        Require(!instancing.GetInstance(firstId) && instancing.GetInstance(secondId),
            "destroying one instance affected another");
        Require(instancing.InstanceCount() == 1, "instance count was not updated");
        Require(instancing.UnregisterTemplate("combat-level"), "template removal failed");
        Require(instancing.GetInstance(secondId), "existing instance depended on template lifetime");
    }

    void TestSceneManagerIntegration()
    {
        SceneManager manager;
        Scene& active = manager.NewScene(L"Active Editor Scene");
        const EntityId entity = active.world.CreateEntity("Template Entity");
        active.world.AddComponent<TransformComponent>(entity).position[0] = 7.0f;

        std::string error;
        Require(manager.RegisterSceneTemplate("editor-template", active, &error), error.c_str());
        std::string instanceId;
        Require(manager.InstantiateSceneTemplate("editor-template", instanceId, &error), error.c_str());
        const Scene* instance = manager.GetSceneInstance(instanceId);
        Require(instance && instance->world.EntityCount() == 1,
            "SceneManager did not expose the instantiated scene");
        Require(instance->world.GetWorldId() != active.world.GetWorldId(),
            "SceneManager instance shares the active scene World");
        Require(manager.DestroySceneInstance(instanceId),
            "SceneManager did not destroy its managed instance");
    }

    void TestInvalidTemplateAndDirectSceneClone()
    {
        SceneInstancingSystem instancing;
        std::string error;
        std::string instanceId;
        Require(!instancing.InstantiateTemplate("missing", instanceId, &error),
            "missing template was instantiated");
        Require(!error.empty(), "missing-template failure has no diagnostic");

        Scene source = BuildSourceScene();
        Require(instancing.Instantiate(source, instanceId, &error), error.c_str());
        const Scene* instance = instancing.GetInstance(instanceId);
        Require(instance && instance->world.EntityCount() == source.world.EntityCount(),
            "direct scene instancing failed");
        Require(instance->id != source.id, "direct clone reused source scene identity");
        Require(instance->world.GetWorldId() != source.world.GetWorldId(),
            "direct clone reused source ECS world");
        instancing.ClearInstances();
        Require(instancing.InstanceCount() == 0, "ClearInstances did not release instances");
    }
}

int main()
{
    try
    {
        TestTemplateInstancesAreIndependent();
        TestSceneManagerIntegration();
        TestInvalidTemplateAndDirectSceneClone();
        std::cout << "PASS independent scene instances, templates, hierarchy and component cloning\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL scene instancing: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
