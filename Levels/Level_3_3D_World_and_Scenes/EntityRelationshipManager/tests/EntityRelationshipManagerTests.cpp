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
    Require(!relationships.SetOwner(optic, root)); // ownership cycle
    Require(!relationships.SetOwner(mission, weapon)); // only one owner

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

    Require(relationships.DestroyOwnedSubtree(root));
    Require(!world.FindEntity(root) && !world.FindEntity(weapon) && !world.FindEntity(optic));
    Require(world.FindEntity(mission) && world.FindEntity(target));
    Require(relationships.Relationships().empty());
    return 0;
}
