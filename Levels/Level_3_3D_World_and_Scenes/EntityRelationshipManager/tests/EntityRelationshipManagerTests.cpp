#include "GPlatform/Scene/EntityRelationshipManager.hpp"
#include <cstdlib>
#include <vector>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Scene;
    World world;
    EntityRelationshipManager relationships(world);
    const auto root = world.CreateEntity("Root");
    const auto weapon = world.CreateEntity("Weapon");
    const auto optic = world.CreateEntity("Optic");
    const auto mission = world.CreateEntity("Mission");
    const auto target = world.CreateEntity("Target");

    Require(relationships.SetOwner(root, weapon, "equipment"));
    Require(relationships.SetOwner(weapon, optic, "attachment"));
    Require(relationships.GetOwner(weapon) == root);
    Require(relationships.GetOwnedEntities(root).size() == 1);
    // Rebinding an owned entity is supported and removes its former incoming edge.
    Require(relationships.SetOwner(optic, root));
    Require(relationships.GetOwner(optic) == root);
    Require(relationships.GetOwnedEntities(weapon).empty());
    // Reparenting an ancestor beneath its descendant would create a cycle.
    Require(!relationships.SetOwner(root, optic));
    Require(relationships.GetOwner(weapon) == root);
    Require(relationships.SetOwner(weapon, mission)); // rebind removes the previous owner edge
    Require(relationships.GetOwner(weapon) == mission);
    const auto rootOwnedAfterRebind = relationships.GetOwnedEntities(root);
    Require(rootOwnedAfterRebind.size() == 1 && rootOwnedAfterRebind.front() == optic);

    Require(relationships.AddDependency(mission, weapon, "loadout"));
    Require(relationships.AddDependency(mission, target, "objective"));
    Require(!relationships.AddDependency(weapon, mission)); // dependency cycle
    std::vector<EntityId> order;
    Require(relationships.DependencyOrder(order));
    auto missionAt = std::find(order.begin(), order.end(), mission);
    auto weaponAt = std::find(order.begin(), order.end(), weapon);
    Require(weaponAt < missionAt);

    Require(relationships.AddReference(root, target, "observes"));
    Require(relationships.AddReference(target, root, "observed-by"));
    Require(!relationships.AddReference(root, target, "observes"));
    Require(relationships.Outgoing(root, EntityRelationshipKind::Reference).size() == 1);
    Require(relationships.Incoming(target, EntityRelationshipKind::Reference).size() == 1);
    Require(relationships.Remove(root, target, EntityRelationshipKind::Reference));
    Require(!relationships.Remove(root, target, EntityRelationshipKind::Reference));

    // Direct World deletion must not leave a visible dangling relationship. Reusing
    // the same numeric ID must not revive the old edge (generation-aware endpoints).
    const auto transient = world.CreateEntity("Transient");
    Require(relationships.AddReference(mission, transient, "temporary"));
    const auto transientHandle = world.GetHandle(transient);
    Require(world.DestroyEntity(transientHandle));
    const auto replacement = world.CreateEntity("Replacement", transient);
    Require(replacement == transient);
    // First graph access happens only after the numeric ID has been reused.
    Require(relationships.Outgoing(mission, EntityRelationshipKind::Reference).empty());

    // A failed rebind must preserve the previous valid owner relationship.
    const auto branch = world.CreateEntity("Branch");
    const auto leaf = world.CreateEntity("Leaf");
    const auto alternateOwner = world.CreateEntity("AlternateOwner");
    Require(relationships.SetOwner(branch, alternateOwner));
    Require(relationships.SetOwner(leaf, branch));
    Require(!relationships.SetOwner(branch, leaf));
    Require(relationships.GetOwner(branch) == alternateOwner);
    Require(relationships.GetOwner(leaf) == branch);
    Require(relationships.DestroyOwnedSubtree(alternateOwner));

    Require(relationships.DestroyOwnedSubtree(root));
    Require(!world.FindEntity(root) && !world.FindEntity(optic));
    Require(world.FindEntity(mission) && world.FindEntity(weapon) && world.FindEntity(target));
    Require(relationships.DestroyOwnedSubtree(mission));
    Require(!world.FindEntity(mission) && !world.FindEntity(weapon));
    Require(world.FindEntity(target));
    Require(!world.FindEntity(alternateOwner) && !world.FindEntity(branch) && !world.FindEntity(leaf));
    Require(relationships.Relationships().empty());
    return 0;
}
