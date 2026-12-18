#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/EntityRelationshipManager.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"
#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Scene/WorldSerializer.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace GPlatform::Scene;

    struct HealthComponent { std::uint64_t value = 0; };
    struct MarkerComponent { std::uint32_t value = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void RegisterCodecs(WorldSerializer& serializer)
    {
        serializer.Register<HealthComponent>("tests.health", 1,
            [](std::ostream& out, const HealthComponent& value)
            {
                out.write(reinterpret_cast<const char*>(&value.value), sizeof(value.value));
            },
            [](std::istream& in, std::uint32_t)
            {
                HealthComponent value;
                in.read(reinterpret_cast<char*>(&value.value), sizeof(value.value));
                if (!in) throw std::runtime_error("Truncated health component");
                return value;
            });
        serializer.RegisterBinary<MarkerComponent>("tests.marker");
        serializer.RegisterCoreComponents();
    }

    void TestWorldQuerySystemsAndLifecycle()
    {
        constexpr std::size_t entityCount = 12000;
        GPlatform::Core::EventBus events;
        std::atomic<std::size_t> created{0}, componentChanges{0}, destroyed{0};
        events.Subscribe<EntityCreatedEvent>([&](const auto&) { ++created; });
        events.Subscribe<ComponentChangedEvent>([&](const auto&) { ++componentChanges; });
        events.Subscribe<EntityDestroyedEvent>([&](const auto&) { ++destroyed; });

        World world;
        world.SetEventBus(&events);
        world.ReserveEntities(entityCount);
        world.ReserveComponents<HealthComponent>(entityCount);
        world.ReserveComponents<MarkerComponent>(entityCount);

        std::vector<EntityId> ids;
        std::vector<EntityHandle> handles;
        ids.reserve(entityCount);
        handles.reserve(entityCount);
        for (std::size_t i = 0; i < entityCount; ++i)
        {
            const auto id = world.CreateEntity("stress-" + std::to_string(i));
            ids.push_back(id);
            handles.push_back(world.GetHandle(id));
            world.AddComponent<HealthComponent>(id, HealthComponent{static_cast<std::uint64_t>(i)});
            if ((i % 3) == 0)
                world.AddComponent<MarkerComponent>(id, MarkerComponent{static_cast<std::uint32_t>(i)});
        }

        Require(world.EntityCount() == entityCount, "Bulk entity creation lost entities.");
        Require(world.ComponentCount<HealthComponent>() == entityCount, "Health pool size mismatch.");
        Require(world.ComponentCount<MarkerComponent>() == (entityCount + 2) / 3,
            "Marker pool size mismatch.");
        Require(created.load() == entityCount, "Entity creation events were lost.");

        auto query = world.Query().With<HealthComponent>().Without<MarkerComponent>()
            .Where<HealthComponent>([](const auto& health) { return (health.value % 2) == 0; });
        const auto expected = entityCount / 3; // even indices not divisible by three
        Require(query.Count() == expected, "Filtered archetype query returned an unexpected count.");
        const auto selected = query.ToVector();
        Require(selected.size() == expected, "Query materialization disagrees with Count.");

        std::size_t visited = 0;
        world.ForEach<HealthComponent>([&](EntityId, HealthComponent& health)
        {
            ++visited;
            health.value += 1;
        });
        Require(visited == entityCount, "Component iteration skipped stress entities.");

        SystemScheduler scheduler;
        std::size_t observedSystems = 0;
        scheduler.SetExecutionObserver([&](const std::string& name, double elapsed, bool success, const std::string&)
        {
            Require(name == "health-tick" && elapsed >= 0.0 && success,
                "Scheduler observer received invalid execution data.");
            ++observedSystems;
        });
        const auto system = scheduler.RegisterSystem("health-tick", 0,
            [](World& target, float delta)
            {
                target.ForEach<HealthComponent>([delta](EntityId, HealthComponent& health)
                {
                    health.value += static_cast<std::uint64_t>(delta * 10.0f);
                });
            });
        Require(system != 0 && scheduler.SystemCount() == 1, "System registration failed.");
        scheduler.Update(world, 0.5f);
        Require(observedSystems == 1, "System execution was not observed.");
        Require(scheduler.SetEnabled(system, false), "System disable failed.");
        scheduler.Update(world, 0.5f);
        Require(observedSystems == 1, "Disabled system executed.");
        Require(scheduler.UnregisterSystem(system), "System unregister failed.");

        const auto oldHandle = handles.front();
        Require(world.DestroyEntity(oldHandle), "Handle-based entity destruction failed.");
        Require(!world.IsAlive(oldHandle), "Destroyed entity handle remained alive.");
        Require(!world.DestroyEntity(oldHandle), "Stale entity handle destroyed an entity.");
        Require(world.EntityCount() == entityCount - 1, "Entity count incorrect after destruction.");
        Require(destroyed.load() == 1, "Entity destruction event count mismatch.");

        const auto cursor = world.GetChangeCursor();
        const auto journal = world.ReadChangesSince(0, 64);
        Require(journal.complete && !journal.changes.empty() && journal.nextCursor <= cursor,
            "World change journal did not return a valid bounded batch.");
        Require(world.AcknowledgeChangesThrough(journal.nextCursor),
            "World change journal acknowledgement failed.");
        Require(!world.AcknowledgeChangesThrough(world.GetChangeCursor() + 1),
            "World accepted an acknowledgement beyond its cursor.");

        (void)componentChanges;
    }

    void TestStructuralMutationDuringUpdates()
    {
        struct TickComponent { std::uint32_t value = 0; };
        struct AddedDuringUpdate { std::uint32_t value = 0; };

        World world;
        const auto first = world.CreateEntity("first");
        const auto second = world.CreateEntity("second");
        const auto third = world.CreateEntity("third");
        for (const auto id : {first, second, third})
            world.AddComponent<TickComponent>(id, TickComponent{});

        SystemScheduler scheduler;
        std::size_t visited = 0;
        const auto updateCursor = world.GetChangeCursor();
        scheduler.RegisterSystem("structural-mutation", 0,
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

        World queried;
        const auto queryFirst = queried.CreateEntity("query-first");
        const auto querySecond = queried.CreateEntity("query-second");
        const auto queryThird = queried.CreateEntity("query-third");
        for (const auto id : {queryFirst, querySecond, queryThird})
            queried.AddComponent<TickComponent>(id, TickComponent{});

        std::size_t queryVisits = 0;
        const auto query = queried.Query().With<TickComponent>();
        const auto matched = query.Each([&](EntityId id)
        {
            ++queryVisits;
            if (id == queryFirst)
            {
                queried.AddComponent<AddedDuringUpdate>(id, AddedDuringUpdate{9});
                Require(queried.RemoveComponent<TickComponent>(querySecond),
                    "Query callback could not remove a pending component.");
                Require(queried.DestroyEntity(queryThird),
                    "Query callback could not destroy a pending entity.");
                const auto created = queried.CreateEntity("query-created-during-update");
                queried.AddComponent<TickComponent>(created, TickComponent{});
            }
        });
        Require(matched == 1 && queryVisits == 1,
            "EntityQuery::Each did not revalidate candidates after structural mutations.");
        Require(queried.EntityCount() == 2 && queried.ComponentCount<TickComponent>() == 1,
            "EntityQuery structural mutation left inconsistent world state.");
        Require(queried.HasComponent<AddedDuringUpdate>(queryFirst),
            "EntityQuery callback component creation was lost.");
    }

    void TestRelationshipsAndTransactionalSerialization()
    {
        World source;
        const auto root = source.CreateEntity("root");
        const auto child = source.CreateEntity("child");
        const auto dependent = source.CreateEntity("dependent");
        Require(source.SetParent(child, root), "World hierarchy integration failed.");

        EntityRelationshipManager relationships(source);
        Require(relationships.SetOwner(child, root, "attachment"), "Ownership relationship failed.");
        Require(relationships.AddDependency(dependent, child, "requires-child"), "Dependency relationship failed.");
        Require(!relationships.AddDependency(child, dependent, "cycle"), "Dependency cycle was accepted.");
        std::vector<EntityId> order;
        Require(relationships.DependencyOrder(order), "Dependency topological ordering failed.");
        Require(order.size() == 3, "Dependency ordering omitted entities.");

        source.AddComponent<HealthComponent>(root, HealthComponent{900});
        source.AddComponent<MarkerComponent>(child, MarkerComponent{42});

        WorldSerializer serializer;
        RegisterCodecs(serializer);
        std::stringstream archive(std::ios::in | std::ios::out | std::ios::binary);
        std::string error;
        Require(serializer.Save(source, archive, &error), "ECS serialization failed.");
        World restored;
        Require(serializer.Load(restored, archive, &error), "ECS deserialization failed.");
        Require(restored.EntityCount() == source.EntityCount(), "Restored world entity count mismatch.");
        Require(restored.GetParent(child) == root, "Restored hierarchy was not preserved.");
        Require(restored.GetComponent<HealthComponent>(root)->value == 900,
            "Restored health component payload mismatch.");
        Require(restored.GetComponent<MarkerComponent>(child)->value == 42,
            "Restored marker component payload mismatch.");

        const auto before = restored.EntityCount();
        std::stringstream corrupt("not-an-ecs-archive", std::ios::in | std::ios::binary);
        Require(!serializer.Load(restored, corrupt, &error), "Corrupt archive was accepted.");
        Require(restored.EntityCount() == before, "Failed load modified the destination world.");
    }

    void TestParallelIndependentWorldStress()
    {
        constexpr std::size_t workerCount = 4;
        constexpr std::size_t perWorld = 3000;
        std::atomic<std::size_t> completed{0};
        std::vector<std::thread> workers;
        workers.reserve(workerCount);
        for (std::size_t worker = 0; worker < workerCount; ++worker)
        {
            workers.emplace_back([&, worker]
            {
                try
                {
                    World world;
                    world.ReserveEntities(perWorld);
                    for (std::size_t i = 0; i < perWorld; ++i)
                    {
                        const auto id = world.CreateEntity("parallel");
                        world.AddComponent<HealthComponent>(id,
                            HealthComponent{static_cast<std::uint64_t>(worker * perWorld + i)});
                    }
                    const auto query = world.Query().With<HealthComponent>();
                    if (query.Count() != perWorld) return;
                    const auto entities = query.ToVector();
                    if (entities.size() != perWorld) return;
                    completed.fetch_add(1, std::memory_order_relaxed);
                }
                catch (...) {}
            });
        }
        for (auto& worker : workers) worker.join();
        Require(completed.load() == workerCount, "Independent ECS world stress worker failed.");
    }
}

int main()
{
    try
    {
        TestWorldQuerySystemsAndLifecycle();
        std::cout << "PASS ECS bulk entity/component, archetype query, scheduler and lifecycle stress\n";
        TestStructuralMutationDuringUpdates();
        std::cout << "PASS ECS structural component/entity mutation during update callbacks\n";
        TestRelationshipsAndTransactionalSerialization();
        std::cout << "PASS ECS relationships, dependency ordering and transactional serialization integration\n";
        TestParallelIndependentWorldStress();
        std::cout << "PASS parallel independent-world ECS stress\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL ECS stress/integration: " << error.what() << '\n';
        return 1;
    }
}
