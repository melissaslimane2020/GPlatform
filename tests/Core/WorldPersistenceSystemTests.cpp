#include "GPlatform/Scene/WorldPersistenceSystem.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{
    using namespace GPlatform::Scene;
    struct UnsupportedComponent { int payload = 0; };

    void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    void TestRoundTripPreservesEntitiesComponentsAndHierarchy()
    {
        World source;
        const EntityId root = source.CreateEntity("Root", 100);
        const EntityId child = source.CreateEntity("Child", 200);
        source.FindEntity(root)->enabled = false;
        TransformComponent transform;
        transform.position[0] = 12.5f;
        transform.rotation[1] = 0.75f;
        transform.scale[2] = 2.0f;
        source.AddComponent<TransformComponent>(child, transform);
        source.AddComponent<ModelComponent>(child, ModelComponent{"asset-character-guid"});
        source.AddComponent<ActorKindComponent>(child, ActorKindComponent{ActorKind::Vehicle});
        Require(source.SetParent(child, root), "Could not establish source hierarchy.");

        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.roundtrip.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        WorldPersistenceSystem persistence;
        const auto saved = persistence.Save(source, "world-main", L"Main World", path);
        Require(saved.success && saved.entities == 2, "World snapshot save failed.");

        World restored;
        const auto loaded = persistence.Load(restored, path);
        Require(loaded.success && loaded.entities == 2, "World snapshot restore failed.");
        Require(restored.FindEntity(root) && restored.FindEntity(child), "Stable entity IDs were not restored.");
        Require(!restored.FindEntity(root)->enabled, "Entity enabled state was not restored.");
        Require(restored.GetParent(child) == root, "Parent/child relationship was not restored.");
        const auto* restoredTransform = restored.GetComponent<TransformComponent>(child);
        Require(restoredTransform && restoredTransform->position[0] == 12.5f &&
            restoredTransform->rotation[1] == 0.75f && restoredTransform->scale[2] == 2.0f,
            "Transform component values were not restored.");
        const auto* model = restored.GetComponent<ModelComponent>(child);
        Require(model && model->assetGuid == "asset-character-guid", "Model asset reference was not restored.");
        const auto* actor = restored.GetComponent<ActorKindComponent>(child);
        Require(actor && actor->kind == ActorKind::Vehicle, "Actor classification was not restored.");
        std::filesystem::remove(path, ignored);
    }

    void TestUnsupportedComponentIsRejectedWithoutWriting()
    {
        World world;
        const EntityId entity = world.CreateEntity("Unsupported");
        world.AddComponent<UnsupportedComponent>(entity, UnsupportedComponent{42});
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.unsupported.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        WorldPersistenceSystem persistence;
        const auto result = persistence.Save(world, "unsupported", L"Unsupported", path);
        Require(!result.success, "An unregistered component type was silently accepted.");
        Require(!std::filesystem::exists(path), "Rejected snapshot unexpectedly created a file.");
        Require(world.EntityCount() == 1, "Failed save modified the live world.");
    }

    void TestCorruptLoadLeavesDestinationUnchanged()
    {
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.corrupt.gscene";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << "not a GPlatform scene";
        }
        World destination;
        const EntityId keep = destination.CreateEntity("Keep");
        WorldPersistenceSystem persistence;
        const auto result = persistence.Load(destination, path);
        Require(!result.success, "Corrupt snapshot was accepted.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(keep),
            "Failed load partially replaced the destination world.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
}

int main()
{
    try
    {
        TestRoundTripPreservesEntitiesComponentsAndHierarchy();
        std::cout << "PASS world persistence round-trip\n";
        TestUnsupportedComponentIsRejectedWithoutWriting();
        std::cout << "PASS unsupported component rejection\n";
        TestCorruptLoadLeavesDestinationUnchanged();
        std::cout << "PASS failed load preserves live world\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world persistence: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
