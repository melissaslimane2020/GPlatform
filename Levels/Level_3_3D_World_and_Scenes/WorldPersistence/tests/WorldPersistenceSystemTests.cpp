#include "GPlatform/Scene/WorldPersistenceSystem.hpp"
#include "GPlatform/Scene/IncrementalWorldSerializer.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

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
    struct CounterComponent { std::uint32_t value = 0; };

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

    void TestChecksumDetectsModifiedSceneAndPreservesDestination()
    {
        World source;
        const EntityId id = source.CreateEntity("Checksum protected scene", 811);
        source.AddComponent<TransformComponent>(id, TransformComponent{});
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.checksum.gscene";
        WorldPersistenceSystem persistence;
        const auto saved = persistence.Save(source, "checksum-world", L"Checksum World", path);
        Require(saved.success, "Could not save checksum-protected scene.");

        std::ifstream input(path, std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(input)), {});
        const auto target = bytes.find("Checksum protected scene");
        Require(target != std::string::npos, "Could not locate scene payload for corruption test.");
        bytes[target] = bytes[target] == 'C' ? 'X' : 'C';
        {
            std::ofstream output(path, std::ios::binary | std::ios::trunc);
            output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }

        World destination;
        const EntityId keep = destination.CreateEntity("Keep destination");
        const auto loaded = persistence.Load(destination, path);
        Require(!loaded.success, "Modified scene payload passed SHA-256 verification.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(keep),
            "Checksum failure mutated the live destination world.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }


    void TestLegacySceneVersionMigratesAudioRecords()
    {
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.legacy-v5.gscene";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << R"(GPLATFORM_SCENE 5
SCENE "legacy-world" "Legacy Scene"
ENTITY 7 1 "Legacy audio entity"
AUDIO_SOURCE 7 "engine" "asset-42" "Master" 0.8 1.0 1 0 1 1 2 3 0.5 25
)";
        }

        Scene restored;
        Require(SceneSerializer::Load(restored, path), "A supported v5 scene did not migrate to the current schema.");
        Require(restored.id == "legacy-world" && restored.world.FindEntity(7),
            "Legacy scene identity or entity was not restored.");
        const auto* audio = restored.world.GetComponent<AudioSourceComponent>(7);
        Require(audio && audio->sources.size() == 1, "Migrated legacy audio source was not restored.");
        const auto& source = audio->sources.front();
        Require(source.sourceId == "engine" && source.assetGuid == "asset-42" &&
            source.displayName.empty() && source.dopplerFactor == 1.0f &&
            source.priority == 1.0f && source.playOnAwake && source.spatialBlend == 1.0f,
            "Legacy audio migration did not populate the documented v6-v9 defaults.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }


    void TestFailedLegacyMigrationDoesNotMutateScene()
    {
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.failed-migration.gscene";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << R"(GPLATFORM_SCENE 5
SCENE "failed-migration" "Failed Migration"
ENTITY 15 1 "Legacy entity"
AUDIO_SOURCE 15 "incomplete"
)";
        }

        Scene destination;
        destination.id = "preserve-after-migration-failure";
        const EntityId keep = destination.world.CreateEntity("Keep after migration failure", 151);
        Require(!SceneSerializer::Load(destination, path),
            "A malformed legacy audio record unexpectedly passed schema migration.");
        Require(destination.id == "preserve-after-migration-failure" &&
            destination.world.EntityCount() == 1 && destination.world.FindEntity(keep),
            "A failed schema migration partially replaced the destination scene.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    void TestMalformedKnownRecordIsRejectedWithoutMutatingScene()
    {
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.invalid-record.gscene";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << R"(GPLATFORM_SCENE 8
SCENE "invalid-world" "Invalid Scene"
ENTITY 9 1 "Must not load" unexpected-field
)";
        }

        Scene destination;
        destination.id = "keep-scene";
        destination.name = L"Keep Scene";
        const EntityId keep = destination.world.CreateEntity("Keep destination", 91);
        Require(!SceneSerializer::Load(destination, path),
            "A known ENTITY record with trailing fields was accepted.");
        Require(destination.id == "keep-scene" && destination.name == L"Keep Scene" &&
            destination.world.EntityCount() == 1 && destination.world.FindEntity(keep),
            "A malformed scene partially replaced the destination scene.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    void TestForwardCompatiblePartialRestoreRetainsUnknownRecords()
    {
        const auto path = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.partial-forward-restore.gscene";
        const std::string opaque = R"(FUTURE_COMPONENT 12 "opaque payload with spaces")";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << "GPLATFORM_SCENE 8\n"
                 << "SCENE \"forward-world\" \"Forward Compatible Scene\"\n"
                 << "ENTITY 12 1 \"Known entity\"\n"
                 << "TRANSFORM 12 1 2 3 0 0 0 1 1 1\n"
                 << opaque << "\n";
        }

        Scene restored;
        Require(SceneSerializer::Load(restored, path),
            "A scene containing a valid known subset and an opaque future record did not restore.");
        Require(restored.world.FindEntity(12) && restored.world.GetComponent<TransformComponent>(12),
            "Known scene data was not restored alongside an unknown component record.");
        Require(restored.unknownComponentRecords.size() == 1 &&
            restored.unknownComponentRecords.front() == opaque,
            "Unknown forward-compatible record was not retained verbatim.");

        const auto rewritten = std::filesystem::temp_directory_path() /
            "GPlatform.WorldPersistence.partial-forward-restore-resaved.gscene";
        Require(SceneSerializer::Save(restored, rewritten),
            "Partially restored scene could not be saved without discarding opaque records.");
        Scene reloaded;
        Require(SceneSerializer::Load(reloaded, rewritten) &&
            reloaded.unknownComponentRecords.size() == 1 &&
            reloaded.unknownComponentRecords.front() == opaque,
            "Opaque future component record did not survive a save/reload cycle.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        std::filesystem::remove(rewritten, ignored);
    }

    void TestIncrementalDeltaWritesOnlyChangedEntitiesAndAppliesDeletes()
    {
        World source;
        const EntityId removed = source.CreateEntity("Removed", 501);
        const EntityId changed = source.CreateEntity("Changed", 502);
        source.AddComponent<CounterComponent>(changed, CounterComponent{7});

        WorldSerializer serializer;
        serializer.RegisterCoreComponents();
        serializer.Register<CounterComponent>("test.counter", 1,
            [](std::ostream& out, const CounterComponent& value) {
                out.write(reinterpret_cast<const char*>(&value.value), sizeof(value.value));
            },
            [](std::istream& in, std::uint32_t) {
                CounterComponent value;
                in.read(reinterpret_cast<char*>(&value.value), sizeof(value.value));
                if (!in) throw std::runtime_error("Truncated counter component.");
                return value;
            });

        World restored;
        std::uint64_t sourceCursor = 0;
        std::uint64_t restoredCursor = 0;
        std::string error;
        IncrementalSerializationStats initialStats;
        std::ostringstream initial(std::ios::out | std::ios::binary);
        Require(IncrementalWorldSerializer::SaveDelta(source, serializer, sourceCursor,
            initial, &initialStats, &error), "Initial incremental snapshot failed.");
        std::istringstream initialInput(initial.str(), std::ios::in | std::ios::binary);
        Require(IncrementalWorldSerializer::ApplyDelta(restored, serializer,
            restoredCursor, initialInput, &error), "Initial incremental snapshot could not be applied.");
        sourceCursor = initialStats.toCursor;
        Require(restoredCursor == sourceCursor && restored.EntityCount() == 2,
            "Initial incremental synchronization did not establish a baseline.");

        Require(source.UpdateComponent<CounterComponent>(changed,
            [](CounterComponent& value) { value.value = 99; }),
            "Could not mutate source component.");
        Require(source.DestroyEntity(removed), "Could not delete source entity.");

        IncrementalSerializationStats deltaStats;
        std::ostringstream delta(std::ios::out | std::ios::binary);
        Require(IncrementalWorldSerializer::SaveDelta(source, serializer, sourceCursor,
            delta, &deltaStats, &error), "Incremental delta save failed.");
        Require(deltaStats.changedEntities == 2 && deltaStats.deletedEntities == 1,
            "Delta did not coalesce updates and represent deletion as a tombstone.");

        std::istringstream deltaInput(delta.str(), std::ios::in | std::ios::binary);
        Require(IncrementalWorldSerializer::ApplyDelta(restored, serializer,
            restoredCursor, deltaInput, &error), "Incremental delta apply failed.");
        Require(restoredCursor == deltaStats.toCursor, "Incremental consumer cursor was not advanced.");
        Require(restored.FindEntity(removed) == nullptr, "Deleted entity remained in the restored world.");
        const auto* counter = restored.GetComponent<CounterComponent>(changed);
        Require(counter && counter->value == 99, "Changed component was not incrementally restored.");

        std::ostringstream repeated(std::ios::out | std::ios::binary);
        IncrementalSerializationStats repeatedStats;
        Require(IncrementalWorldSerializer::SaveDelta(source, serializer, sourceCursor,
            repeated, &repeatedStats, &error), "Repeated delta read failed.");
        Require(repeatedStats.changedEntities == 2,
            "An unacknowledged consumer cursor unexpectedly discarded journal history.");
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
        TestChecksumDetectsModifiedSceneAndPreservesDestination();
        std::cout << "PASS SHA-256 detects scene corruption\n";
        TestLegacySceneVersionMigratesAudioRecords();
        std::cout << "PASS legacy scene schema migration\n";
        TestFailedLegacyMigrationDoesNotMutateScene();
        std::cout << "PASS failed legacy migration preserves destination\n";
        TestMalformedKnownRecordIsRejectedWithoutMutatingScene();
        std::cout << "PASS malformed scene record rejection\n";
        TestForwardCompatiblePartialRestoreRetainsUnknownRecords();
        std::cout << "PASS partial forward-compatible scene restore\n";
        TestIncrementalDeltaWritesOnlyChangedEntitiesAndAppliesDeletes();
        std::cout << "PASS incremental entity delta and deletion\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world persistence: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
