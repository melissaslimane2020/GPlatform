#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/World.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace
{
    using namespace GPlatform::Scene;

    struct TickComponent { std::uint32_t value = 0; };
    struct AddedDuringUpdate { std::uint32_t value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestForEachStructuralMutation()
    {
        World world;
        const auto first = world.CreateEntity("first");
        const auto second = world.CreateEntity("second");
        const auto third = world.CreateEntity("third");
        for (const auto id : {first, second, third})
            world.AddComponent<TickComponent>(id, TickComponent{});

        SystemScheduler scheduler;
        std::size_t visited = 0;
        const auto updateCursor = world.GetChangeCursor();
        (void)scheduler.RegisterSystem("structural-mutation", 0,
            [&](World& target, float)
            {
                target.ForEach<TickComponent>([&](EntityId id, TickComponent& tick)
                {
                    ++visited;
                    const bool updated = target.UpdateComponent<TickComponent>(id,
                        [](TickComponent& component) { ++component.value; });
                    Require(updated && tick.value == 1,
                        "Managed component update during iteration was not applied.");

                    if (id == first)
                    {
                        target.AddComponent<AddedDuringUpdate>(first, AddedDuringUpdate{7});
                        Require(target.RemoveComponent<TickComponent>(second),
                            "Removing a pending entity component during update failed.");
                        Require(target.DestroyEntity(third),
                            "Destroying a pending entity during update failed.");
                        const auto created = target.CreateEntity("created-during-update");
                        target.AddComponent<TickComponent>(created, TickComponent{});
                    }
                });
            });
        scheduler.Update(world, 1.0f);

        Require(visited == 1, "ForEach did not skip entities invalidated before their turn.");
        Require(world.GetComponent<TickComponent>(first)->value == 1,
            "ForEach did not apply the in-callback component update.");
        Require(world.HasComponent<AddedDuringUpdate>(first),
            "Adding a component during update was lost.");
        Require(!world.HasComponent<TickComponent>(second),
            "Removed component remained after update.");
        Require(!world.FindEntity(third), "Destroyed entity remained after update.");
        Require(world.EntityCount() == 3, "Entity creation/destruction during update was inconsistent.");
        Require(world.ComponentCount<TickComponent>() == 2,
            "Component pool count is inconsistent after structural update.");

        const auto updateBatch = world.ReadChangesSince(updateCursor);
        bool updateWasJournaled = false;
        for (const auto& change : updateBatch.changes)
            if (change.kind == WorldChangeKind::ComponentUpdated
                && change.component == std::type_index(typeid(TickComponent))
                && change.entity.id == first)
                updateWasJournaled = true;
        Require(updateBatch.complete && updateWasJournaled,
            "Managed component update was not recorded in the world change journal.");
    }

    void TestQueryStructuralMutation()
    {
        World world;
        const auto first = world.CreateEntity("query-first");
        const auto second = world.CreateEntity("query-second");
        const auto third = world.CreateEntity("query-third");
        for (const auto id : {first, second, third})
            world.AddComponent<TickComponent>(id, TickComponent{});

        std::size_t visits = 0;
        const auto query = world.Query().With<TickComponent>();
        const auto matched = query.Each([&](EntityId id)
        {
            ++visits;
            if (id == first)
            {
                world.AddComponent<AddedDuringUpdate>(id, AddedDuringUpdate{9});
                Require(world.RemoveComponent<TickComponent>(second),
                    "Query callback could not remove a pending component.");
                Require(world.DestroyEntity(third),
                    "Query callback could not destroy a pending entity.");
                const auto created = world.CreateEntity("query-created-during-update");
                world.AddComponent<TickComponent>(created, TickComponent{});
            }
        });

        Require(matched == 1 && visits == 1,
            "EntityQuery::Each did not revalidate candidates after structural mutations.");
        Require(world.EntityCount() == 2 && world.ComponentCount<TickComponent>() == 2,
            "EntityQuery structural mutation left inconsistent world state.");
        Require(world.HasComponent<AddedDuringUpdate>(first),
            "EntityQuery callback component creation was lost.");
    }
}

int main()
{
    try
    {
        TestForEachStructuralMutation();
        TestQueryStructuralMutation();
        std::cout << "PASS ECS creation, deletion and component mutation during updates\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL ECS mutation during update: " << error.what() << '\n';
        return 1;
    }
}
