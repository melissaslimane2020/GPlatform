#include "GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace
{
    using namespace GPlatform::Scene;

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    WorldSerializer MakeSerializer()
    {
        WorldSerializer serializer;
        serializer.RegisterCoreComponents();
        return serializer;
    }

    struct SnapshotSchemaProbe
    {
        std::uint32_t value = 0;
    };

    std::string Hex(const std::string& value)
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string result;
        result.reserve(value.size() * 2);
        for (const unsigned char byte : value)
        {
            result.push_back(digits[byte >> 4]);
            result.push_back(digits[byte & 0x0f]);
        }
        return result;
    }

    WorldSerializer MakeSchemaSerializer(std::uint32_t schemaVersion)
    {
        WorldSerializer serializer;
        serializer.Register<SnapshotSchemaProbe>("test.snapshot-schema-probe", schemaVersion,
            [](std::ostream& output, const SnapshotSchemaProbe& value) {
                output.write(reinterpret_cast<const char*>(&value.value), sizeof(value.value));
            },
            [](std::istream& input, std::uint32_t) {
                SnapshotSchemaProbe value;
                input.read(reinterpret_cast<char*>(&value.value), sizeof(value.value));
                if (!input) throw std::runtime_error("Truncated schema probe.");
                return value;
            });
        return serializer;
    }

    void TestDifferentialCaptureAndReconstruction()
    {
        WorldSerializer serializer = MakeSerializer();
        DifferentialSceneSnapshotSystem snapshots(serializer);
        Scene scene;
        scene.id = "scene-differential-test";
        scene.name = L"Differential Test";

        const EntityId root = scene.world.CreateEntity("Root", 101);
        const EntityId actor = scene.world.CreateEntity("Actor", 202);
        TransformComponent transform;
        transform.position[0] = 1.0f;
        scene.world.AddComponent<TransformComponent>(actor, transform);
        Require(scene.world.SetParent(actor, root), "Could not create snapshot test hierarchy.");

        const auto baseline = snapshots.Capture(scene, "baseline");
        Require(baseline.success && baseline.snapshot.baseline,
            "Initial differential baseline capture failed.");
        Require(baseline.snapshot.changedEntities == 2,
            "Initial baseline did not include all changed entities.");

        Require(scene.world.UpdateComponent<TransformComponent>(actor,
            [](TransformComponent& value) { value.position[0] = 9.5f; }),
            "Could not update transform before differential capture.");
        const EntityId prop = scene.world.CreateEntity("New Prop", 303);

        const auto second = snapshots.Capture(scene, "after-edit");
        Require(second.success && !second.snapshot.baseline,
            "Second differential snapshot capture failed.");
        Require(second.snapshot.parentSnapshotId == "baseline",
            "Snapshot chain parent ID was not recorded.");
        Require(second.snapshot.changedEntities == 2,
            "Second snapshot stored unchanged entities or missed changed entities.");

        Scene restored;
        restored.id = scene.id;
        restored.name = scene.name;
        std::string error;
        Require(snapshots.Restore(restored, "baseline", &error),
            "Could not reconstruct baseline snapshot.");
        Require(restored.world.FindEntity(root) && restored.world.FindEntity(actor),
            "Baseline reconstruction omitted an entity.");
        Require(restored.world.FindEntity(prop) == nullptr,
            "Baseline reconstruction included a later entity.");
        const auto* baselineTransform = restored.world.GetComponent<TransformComponent>(actor);
        Require(baselineTransform && baselineTransform->position[0] == 1.0f,
            "Baseline reconstruction did not preserve the original component value.");

        Require(snapshots.Restore(restored, "after-edit", &error),
            "Could not reconstruct chained differential snapshot.");
        const auto* updatedTransform = restored.world.GetComponent<TransformComponent>(actor);
        Require(updatedTransform && updatedTransform->position[0] == 9.5f,
            "Differential reconstruction did not apply the changed component.");
        Require(restored.world.FindEntity(prop) != nullptr,
            "Differential reconstruction did not create the new entity.");
        Require(restored.world.GetParent(actor) == root,
            "Differential reconstruction did not preserve hierarchy.");
        Require(restored.dirty, "Restored scene was not marked dirty.");

        const auto listed = snapshots.List(scene.id);
        Require(listed.size() == 2 && listed[0].id == "baseline" &&
            listed[1].id == "after-edit", "Snapshot history listing is inconsistent.");
    }

    void TestDeletionDeltaAndLeafRetention()
    {
        WorldSerializer serializer = MakeSerializer();
        DifferentialSceneSnapshotSystem snapshots(serializer);
        Scene scene;
        scene.id = "scene-delete-test";
        const EntityId keep = scene.world.CreateEntity("Keep", 11);
        const EntityId remove = scene.world.CreateEntity("Remove", 22);

        Require(snapshots.Capture(scene, "base").success,
            "Could not capture deletion baseline.");
        Require(scene.world.DestroyEntity(remove), "Could not delete test entity.");
        const auto deleted = snapshots.Capture(scene, "deleted");
        Require(deleted.success && deleted.snapshot.deletedEntities == 1,
            "Deletion was not represented as a tombstone.");

        Scene restored;
        restored.id = scene.id;
        std::string error;
        Require(snapshots.Restore(restored, "deleted", &error),
            "Could not restore deletion delta.");
        Require(restored.world.FindEntity(keep) != nullptr &&
            restored.world.FindEntity(remove) == nullptr,
            "Deletion delta reconstructed the wrong entity set.");

        Require(!snapshots.RemoveLeaf(scene.id, "base", &error),
            "Removing a non-leaf snapshot should be rejected.");
        Require(snapshots.RemoveLeaf(scene.id, "deleted", &error),
            "Could not remove newest leaf snapshot.");
        Require(snapshots.List(scene.id).size() == 1,
            "Leaf removal did not preserve its parent baseline.");
        Require(snapshots.ClearHistory(scene.id),
            "Could not clear scene snapshot history.");
        Require(snapshots.List(scene.id).empty(),
            "Cleared snapshot history still contains entries.");
    }

    void TestUnknownSnapshotDoesNotReplaceDestination()
    {
        WorldSerializer serializer = MakeSerializer();
        DifferentialSceneSnapshotSystem snapshots(serializer);
        Scene scene;
        scene.id = "scene-integrity-test";
        (void)scene.world.CreateEntity("Saved", 77);
        Require(snapshots.Capture(scene, "safe").success,
            "Could not capture integrity baseline.");

        Scene destination;
        destination.id = scene.id;
        const EntityId keep = destination.world.CreateEntity("Keep Live", 88);
        // An unknown snapshot ID must be rejected without touching live state.
        std::string error;
        Require(!snapshots.Restore(destination, "missing", &error),
            "Unknown snapshot ID was accepted.");
        Require(destination.world.FindEntity(keep) != nullptr,
            "Failed snapshot restore modified the destination scene.");
    }

    void TestDurableStorageSurvivesSystemRecreation()
    {
        WorldSerializer serializer = MakeSerializer();
        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);

        Scene source;
        source.id = "scene-durable-roundtrip";
        const EntityId entity = source.world.CreateEntity("Persistent Entity", 9001);
        (void)source.world.AddComponent<TransformComponent>(entity, TransformComponent{});
        {
            DifferentialSceneSnapshotSystem writer(serializer);
            std::string error;
            Require(writer.OpenStorage(directory, &error), "Could not open durable snapshot store.");
            const auto baseline = writer.Capture(source, "disk-baseline");
            Require(baseline.success, "Could not persist baseline snapshot.");
            Require(source.world.UpdateComponent<TransformComponent>(entity,
                [](TransformComponent& value) { value.position[1] = 42.0f; }),
                "Could not update entity for durable delta.");
            const auto delta = writer.Capture(source, "disk-delta");
            Require(delta.success, "Could not persist differential snapshot.");
            Require(std::filesystem::exists(directory), "Durable storage directory was not created.");
        }

        // A fresh facade has no in-memory history. Opening the directory must
        // rebuild the chain from the versioned files alone.
        DifferentialSceneSnapshotSystem reopened(serializer);
        std::string error;
        Require(reopened.OpenStorage(directory, &error),
            "Could not recover snapshot history after facade recreation.");
        const auto history = reopened.List(source.id);
        Require(history.size() == 2 && history[0].id == "disk-baseline" &&
            history[1].id == "disk-delta",
            "Recovered durable history has the wrong ordering.");

        Scene destination;
        destination.id = source.id;
        Require(reopened.Restore(destination, "disk-delta", &error),
            "Could not restore a snapshot loaded from durable storage.");
        const auto* transform = destination.world.GetComponent<TransformComponent>(entity);
        Require(transform && transform->position[1] == 42.0f,
            "Durable reopen/restore did not reproduce the saved component state.");

        // A reopened history is intentionally restore-only: the source World's
        // runtime journal identity/cursor cannot be inferred from disk.
        const auto rejectedCapture = reopened.Capture(source, "unsafe-append");
        Require(!rejectedCapture.success,
            "Capture appended to a reopened history without a verified journal continuation.");

        Require(reopened.RemoveLeaf(source.id, "disk-delta", &error),
            "Could not remove a durable leaf snapshot.");
        DifferentialSceneSnapshotSystem afterLeafRemoval(serializer);
        Require(afterLeafRemoval.OpenStorage(directory, &error),
            "Could not reopen storage after durable leaf removal.");
        const auto retained = afterLeafRemoval.List(source.id);
        Require(retained.size() == 1 && retained.front().id == "disk-baseline",
            "Durable leaf removal did not survive reopening.");
        Require(afterLeafRemoval.ClearHistory(source.id),
            "Could not clear a durable scene history.");
        DifferentialSceneSnapshotSystem afterClear(serializer);
        Require(afterClear.OpenStorage(directory, &error),
            "Could not reopen storage after durable history clear.");
        Require(afterClear.List(source.id).empty(),
            "Durable history clear did not survive reopening.");

        std::filesystem::remove_all(directory, ignored);
    }

    void TestDurableStorageRejectsCorruptPayloadWithoutPublishingHistory()
    {
        WorldSerializer serializer = MakeSerializer();
        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots.Corrupt." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);

        Scene source;
        source.id = "scene-corrupt-disk";
        (void)source.world.CreateEntity("Integrity Entity", 9100);
        {
            DifferentialSceneSnapshotSystem writer(serializer);
            std::string error;
            Require(writer.OpenStorage(directory, &error), "Could not create corruption-test store.");
            Require(writer.Capture(source, "corrupt-me").success,
                "Could not write corruption-test snapshot.");
        }

        std::filesystem::path snapshotFile;
        for (const auto& entry : std::filesystem::directory_iterator(directory))
            if (entry.path().extension() == ".gssnap") snapshotFile = entry.path();
        Require(!snapshotFile.empty(), "Durable snapshot file was not published.");
        {
            std::fstream file(snapshotFile, std::ios::binary | std::ios::in | std::ios::out);
            Require(static_cast<bool>(file), "Could not open snapshot for corruption injection.");
            file.seekg(-1, std::ios::end);
            char byte = 0;
            file.read(&byte, 1);
            Require(static_cast<bool>(file), "Could not read snapshot payload byte.");
            byte ^= 0x5a;
            file.seekp(-1, std::ios::end);
            file.write(&byte, 1);
            file.flush();
            Require(static_cast<bool>(file), "Could not inject snapshot corruption.");
        }

        DifferentialSceneSnapshotSystem recovered(serializer);
        std::string error;
        Require(!recovered.OpenStorage(directory, &error),
            "Corrupt durable snapshot was accepted during recovery.");
        Require(!error.empty(), "Corrupt snapshot recovery did not report a diagnostic.");
        Require(recovered.List(source.id).empty(),
            "Failed storage recovery partially published a corrupt history.");
        std::filesystem::remove_all(directory, ignored);
    }


    void TestDurableStorageRejectsBrokenParentLink()
    {
        WorldSerializer serializer = MakeSerializer();
        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots.BrokenParent." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);

        Scene source;
        source.id = "scene-broken-parent";
        (void)source.world.CreateEntity("Baseline Entity", 9250);
        {
            DifferentialSceneSnapshotSystem writer(serializer);
            std::string error;
            Require(writer.OpenStorage(directory, &error), "Could not create broken-parent store.");
            Require(writer.Capture(source, "base").success, "Could not persist broken-parent baseline.");
            (void)source.world.CreateEntity("Child Delta Entity", 9251);
            Require(writer.Capture(source, "child").success, "Could not persist child delta.");
        }

        const std::string childSuffix = "." + Hex("child") + ".gssnap";
        std::filesystem::path childFile;
        for (const auto& entry : std::filesystem::directory_iterator(directory))
        {
            const std::string filename = entry.path().filename().string();
            if (filename.size() >= childSuffix.size() &&
                filename.compare(filename.size() - childSuffix.size(), childSuffix.size(), childSuffix) == 0)
            {
                childFile = entry.path();
                break;
            }
        }
        Require(!childFile.empty(), "Could not locate child snapshot for parent-link corruption.");
        // Envelope offsets: magic + format, scene string, snapshot string, then parent length.
        const auto parentOffset = static_cast<std::streamoff>(
            8 + sizeof(std::uint32_t) + sizeof(std::uint32_t) + source.id.size() +
            sizeof(std::uint32_t) + std::string("child").size() + sizeof(std::uint32_t));
        {
            std::fstream file(childFile, std::ios::binary | std::ios::in | std::ios::out);
            Require(static_cast<bool>(file), "Could not open child snapshot for metadata corruption.");
            file.seekp(parentOffset);
            file.write("lost", 4); // Same byte length as the original parent ID "base".
            file.flush();
            Require(static_cast<bool>(file), "Could not corrupt the child parent reference.");
        }

        DifferentialSceneSnapshotSystem recovered(serializer);
        std::string error;
        Require(!recovered.OpenStorage(directory, &error),
            "Durable recovery accepted a snapshot with a broken parent reference.");
        Require(!error.empty() && recovered.List(source.id).empty(),
            "Broken-parent recovery did not fail atomically with a diagnostic.");
        std::filesystem::remove_all(directory, ignored);
    }

    void TestDurableStorageRejectsMissingDeltaInChain()
    {
        WorldSerializer serializer = MakeSerializer();
        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots.MissingDelta." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);

        Scene source;
        source.id = "scene-missing-delta";
        (void)source.world.CreateEntity("Baseline Entity", 9300);
        {
            DifferentialSceneSnapshotSystem writer(serializer);
            std::string error;
            Require(writer.OpenStorage(directory, &error), "Could not create missing-delta store.");
            Require(writer.Capture(source, "base").success, "Could not persist missing-delta baseline.");
            (void)source.world.CreateEntity("Intermediate Entity", 9301);
            Require(writer.Capture(source, "missing-middle").success, "Could not persist intermediate delta.");
            (void)source.world.CreateEntity("Leaf Entity", 9302);
            Require(writer.Capture(source, "surviving-leaf").success, "Could not persist descendant delta.");
        }

        const std::string lostSuffix = "." + Hex("missing-middle") + ".gssnap";
        bool removed = false;
        for (const auto& entry : std::filesystem::directory_iterator(directory))
        {
            const std::string filename = entry.path().filename().string();
            if (filename.size() >= lostSuffix.size() &&
                filename.compare(filename.size() - lostSuffix.size(), lostSuffix.size(), lostSuffix) == 0)
            {
                Require(std::filesystem::remove(entry.path()), "Could not remove selected delta file.");
                removed = true;
                break;
            }
        }
        Require(removed, "Could not locate the intermediate durable delta selected for removal.");

        DifferentialSceneSnapshotSystem recovered(serializer);
        std::string error;
        Require(!recovered.OpenStorage(directory, &error),
            "Durable recovery accepted a descendant whose required intermediate delta is missing.");
        Require(!error.empty(), "Missing-delta recovery did not report a diagnostic.");
        Require(recovered.List(source.id).empty(),
            "Missing-delta recovery partially published the baseline.");
        std::filesystem::remove_all(directory, ignored);
    }

    void TestSchemaVersionChangeRequiresMigration()
    {
        WorldSerializer oldSerializer = MakeSchemaSerializer(1);
        Scene source;
        source.id = "scene-schema-change";
        const EntityId entity = source.world.CreateEntity("Versioned Entity", 9400);
        SnapshotSchemaProbe component;
        component.value = 1234;
        source.world.AddComponent<SnapshotSchemaProbe>(entity, component);

        WorldSerializer newSerializer = MakeSchemaSerializer(2);
        std::string error;
        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots.SchemaChange." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        {
            DifferentialSceneSnapshotSystem writer(oldSerializer);
            Require(writer.OpenStorage(directory, &error), "Could not create schema-version test store.");
            Require(writer.Capture(source, "disk-schema-v1").success,
                "Could not persist version-1 schema snapshot.");
        }
        DifferentialSceneSnapshotSystem reopened(newSerializer);
        Require(!reopened.OpenStorage(directory, &error),
            "Storage recovery accepted an incompatible component schema.");
        Require(reopened.List(source.id).empty(),
            "Schema-incompatible recovery partially published a history.");

        WorldSerializer migratedSerializer = MakeSchemaSerializer(2);
        migratedSerializer.RegisterMigration<SnapshotSchemaProbe>(1,
            [](const WorldSerializer::Bytes& bytes) { return bytes; });
        DifferentialSceneSnapshotSystem migrated(migratedSerializer);
        Require(migrated.OpenStorage(directory, &error),
            "Recovery rejected a schema change with its required migration registered.");
        Scene restored;
        restored.id = source.id;
        Require(migrated.Restore(restored, "disk-schema-v1", &error),
            "Could not restore a schema-migrated snapshot.");
        const auto* restoredComponent = restored.world.GetComponent<SnapshotSchemaProbe>(entity);
        Require(restoredComponent && restoredComponent->value == component.value,
            "Registered schema migration did not preserve the component value.");
        std::filesystem::remove_all(directory, ignored);
    }

    void TestOpeningStorageCannotDiscardTransientHistory()
    {
        WorldSerializer serializer = MakeSerializer();
        DifferentialSceneSnapshotSystem snapshots(serializer);
        Scene scene;
        scene.id = "scene-open-order";
        (void)scene.world.CreateEntity("Transient", 9200);
        Require(snapshots.Capture(scene, "transient-baseline").success,
            "Could not create transient history for open-order test.");

        const auto directory = std::filesystem::temp_directory_path() /
            ("GPlatform.DifferentialSnapshots.OpenOrder." +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        std::string error;
        Require(!snapshots.OpenStorage(directory, &error),
            "OpenStorage discarded an existing transient history.");
        Require(snapshots.List(scene.id).size() == 1,
            "Rejected OpenStorage modified the transient history.");
        std::filesystem::remove_all(directory, ignored);
    }

}

int main()
{
    try
    {
        TestDifferentialCaptureAndReconstruction();
        std::cout << "PASS differential capture and reconstruction\n";
        TestDeletionDeltaAndLeafRetention();
        std::cout << "PASS deletion delta and snapshot retention\n";
        TestUnknownSnapshotDoesNotReplaceDestination();
        TestDurableStorageSurvivesSystemRecreation();
        std::cout << "PASS durable snapshot storage reopen and restore\\n";
        TestDurableStorageRejectsCorruptPayloadWithoutPublishingHistory();
        std::cout << "PASS durable snapshot corruption recovery\\n";
        TestDurableStorageRejectsBrokenParentLink();
        std::cout << "PASS broken snapshot parent-link rejection\n";
        TestDurableStorageRejectsMissingDeltaInChain();
        std::cout << "PASS missing delta chain rejection\n";
        TestSchemaVersionChangeRequiresMigration();
        std::cout << "PASS component schema version mismatch recovery rejection\n";
        TestOpeningStorageCannotDiscardTransientHistory();
        std::cout << "PASS transient history preservation\n";
        std::cout << "PASS unknown snapshot preserves destination\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL differential scene snapshots: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
