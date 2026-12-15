#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform::Scene;
    World world;
    WorldHierarchyManager hierarchy(world);

    const EntityId worldRoot = world.CreateEntity("World");
    const EntityId level = world.CreateEntity("Level");
    const EntityId player = world.CreateEntity("Player");
    const EntityId weapon = world.CreateEntity("Weapon");
    const EntityId optic = world.CreateEntity("Optic");
    const EntityId light = world.CreateEntity("Light");

    Require(hierarchy.Reparent(level, worldRoot));
    Require(hierarchy.Reparent(player, level));
    Require(hierarchy.Reparent(weapon, player));
    Require(hierarchy.Reparent(optic, weapon));
    Require(hierarchy.Reparent(light, level));

    Require(world.UpdateComponent<TransformComponent>(worldRoot, [](TransformComponent& value) {
        value.position[0] = 10.0f;
    }));
    Require(world.UpdateComponent<TransformComponent>(level, [](TransformComponent& value) {
        value.position[1] = 2.0f;
    }));
    Require(world.UpdateComponent<TransformComponent>(player, [](TransformComponent& value) {
        value.position[2] = 3.0f;
    }));
    WorldTransform playerWorld;
    Require(hierarchy.GetWorldTransform(player, playerWorld));
    Require(playerWorld.matrix[3] == 10.0f);
    Require(playerWorld.matrix[7] == 2.0f);
    Require(playerWorld.matrix[11] == 3.0f);

    Require(!hierarchy.Reparent(worldRoot, optic));
    Require(!hierarchy.Reparent(player, player));
    Require(!hierarchy.Reparent(player, 999999));

    Require(hierarchy.Parent(weapon) == player);
    Require(hierarchy.Children(level).size() == 2);
    Require(hierarchy.SiblingIndex(player) == 0);
    Require(hierarchy.SiblingIndex(light) == 1);
    Require(hierarchy.MoveToFirstSibling(light));
    Require(hierarchy.Children(level).front() == light);
    Require(hierarchy.SiblingIndex(light) == 0);
    Require(hierarchy.MoveSiblingDown(light));
    Require(hierarchy.Children(level).back() == light);
    Require(hierarchy.MoveSiblingUp(light));
    Require(hierarchy.Children(level).front() == light);
    Require(!hierarchy.MoveSiblingUp(light));
    Require(!hierarchy.SetSiblingIndex(light, 2));
    Require(!hierarchy.SetSiblingIndex(worldRoot, 0));
    Require(hierarchy.MoveToLastSibling(player));
    Require(hierarchy.Children(level).back() == player);
    Require(hierarchy.MoveToFirstSibling(player));
    Require(hierarchy.Children(level).front() == player);
    Require(hierarchy.IsAncestor(worldRoot, optic));
    Require(hierarchy.IsAncestor(player, optic));
    Require(!hierarchy.IsAncestor(optic, player));
    Require(hierarchy.Depth(worldRoot) == 0);
    Require(hierarchy.Depth(optic) == 4);

    const auto descendants = hierarchy.Descendants(level);
    Require(descendants.size() == 4);
    Require(descendants.front() == player);
    Require(descendants.back() == light);
    const auto ancestors = hierarchy.Ancestors(optic);
    Require((ancestors == std::vector<EntityId>{weapon, player, level, worldRoot}));

    auto roots = hierarchy.Roots();
    Require(std::find(roots.begin(), roots.end(), worldRoot) != roots.end());
    Require(std::find(roots.begin(), roots.end(), optic) == roots.end());

    Require(hierarchy.IsEnabledInHierarchy(optic));
    Require(hierarchy.SetEnabledRecursively(player, false));
    Require(!hierarchy.IsEnabledInHierarchy(player));
    Require(!hierarchy.IsEnabledInHierarchy(optic));
    Require(hierarchy.IsEnabledInHierarchy(light));
    Require(hierarchy.SetEnabledRecursively(player, true));
    Require(hierarchy.IsEnabledInHierarchy(optic));

    Require(hierarchy.Detach(weapon));
    Require(hierarchy.Parent(weapon) == 0);
    Require(!hierarchy.IsAncestor(player, optic));
    Require(hierarchy.Reparent(weapon, player));
    Require(hierarchy.Validate().IsValid());

    const auto staleHandle = world.GetHandle(weapon);
    Require(hierarchy.DestroySubtree(weapon));
    Require(!world.IsAlive(staleHandle));
    Require(!world.FindEntity(weapon));
    Require(!world.FindEntity(optic));
    Require(world.FindEntity(player));
    Require(hierarchy.Validate().IsValid());
    return 0;
}
