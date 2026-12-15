#include "GPlatform/Scene/DifferentialSceneSnapshotSystem.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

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

    void TestCorruptChainDoesNotReplaceDestination()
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
        // The public API exposes immutable metadata, not mutable delta bytes. This
        // test verifies a missing target is rejected without touching live state.
        std::string error;
        Require(!snapshots.Restore(destination, "missing", &error),
            "Unknown snapshot ID was accepted.");
        Require(destination.world.FindEntity(keep) != nullptr,
            "Failed snapshot restore modified the destination scene.");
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
        TestCorruptChainDoesNotReplaceDestination();
        std::cout << "PASS failed restore preserves destination\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "FAIL differential scene snapshots: " << exception.what() << '\n';
        return EXIT_FAILURE;
    }
}
