#include "GPlatform/Scene/ComponentReflection.hpp"

#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(bool value) { if (!value) std::abort(); }

    struct HealthComponent
    {
        std::int32_t health = 100;
        bool alive = true;
        std::string faction = "neutral";
        std::uint32_t runtimeId = 7;
    };

    struct WeaponComponent
    {
        double damage = 12.5;
    };

    GPlatform::Scene::ComponentPropertyMetadata Property(
        std::string id, std::string name, GPlatform::Scene::ComponentPropertyKind kind)
    {
        GPlatform::Scene::ComponentPropertyMetadata result;
        result.id = std::move(id);
        result.displayName = std::move(name);
        result.kind = kind;
        return result;
    }
}

int main()
{
    using namespace GPlatform::Scene;

    ComponentReflectionRegistry reflection;
    Require(reflection.RegisterComponent<HealthComponent>(
        "game.health", "Health", "Gameplay", 2, "Runtime health and faction state"));
    Require(reflection.RegisterComponent<WeaponComponent>(
        "game.weapon", "Weapon", "Equipment", 1));
    Require(!reflection.RegisterComponent<HealthComponent>("game.health.duplicate", "Duplicate", "Gameplay"));

    auto health = Property("health", "Health Points", ComponentPropertyKind::SignedInteger);
    health.defaultValue = ComponentPropertyValue{std::int64_t{100}};
    health.minimum = 0.0;
    health.maximum = 1000.0;
    health.description = "Current hit points";
    Require(reflection.RegisterProperty<HealthComponent>("game.health", health, &HealthComponent::health));

    auto alive = Property("alive", "Alive", ComponentPropertyKind::Boolean);
    alive.defaultValue = ComponentPropertyValue{true};
    Require(reflection.RegisterProperty<HealthComponent>("game.health", alive, &HealthComponent::alive));

    auto faction = Property("faction", "Faction", ComponentPropertyKind::String);
    faction.minimumLength = 1;
    faction.maximumLength = 32;
    faction.allowedValues = {std::string("neutral"), std::string("player"), std::string("enemy")};
    Require(reflection.RegisterProperty<HealthComponent>("game.health", faction, &HealthComponent::faction));

    auto runtimeId = Property("runtime_id", "Runtime ID", ComponentPropertyKind::UnsignedInteger);
    runtimeId.editable = false;
    runtimeId.visible = false;
    runtimeId.persistent = false;
    Require(reflection.RegisterProperty<HealthComponent>("game.health", runtimeId, &HealthComponent::runtimeId));

    auto damage = Property("damage", "Damage", ComponentPropertyKind::FloatingPoint);
    damage.minimum = 0.0;
    damage.maximum = 500.0;
    Require(reflection.RegisterProperty<WeaponComponent>("game.weapon", damage, &WeaponComponent::damage));

    Require(!reflection.RegisterProperty<HealthComponent>("game.health", health, &HealthComponent::health));
    Require(!reflection.RegisterProperty<HealthComponent>("game.weapon", health, &HealthComponent::health));

    Require(reflection.RegisterMigration("game.health", 1, 2,
        [](ComponentPropertyMap& properties, std::string* error)
        {
            const auto oldHealth = properties.find("hp");
            if (oldHealth == properties.end())
            {
                if (error) *error = "Legacy health field is missing";
                return false;
            }
            properties["health"] = oldHealth->second;
            properties.erase(oldHealth);
            return true;
        }));
    Require(!reflection.RegisterMigration("game.health", 1, 2,
        [](ComponentPropertyMap&, std::string*) { return true; }));
    Require(reflection.CheckCompatibility("game.health", 2) == ComponentSchemaCompatibility::Exact);
    Require(reflection.CheckCompatibility("game.health", 1) == ComponentSchemaCompatibility::MigrationAvailable);
    Require(reflection.CheckCompatibility("game.health", 3) == ComponentSchemaCompatibility::NewerSchema);
    Require(reflection.CheckCompatibility("game.health", 0) == ComponentSchemaCompatibility::InvalidVersion);
    Require(reflection.CheckCompatibility("missing.component", 1) == ComponentSchemaCompatibility::UnknownComponent);
    Require(reflection.CheckCompatibility("game.weapon", 0) == ComponentSchemaCompatibility::InvalidVersion);

    World world;
    const EntityId soldier = world.CreateEntity("Soldier");
    const EntityId rifle = world.CreateEntity("Rifle");
    world.AddComponent<HealthComponent>(soldier);
    world.AddComponent<WeaponComponent>(rifle);

    const auto healthMetadata = reflection.FindComponent("game.health");
    Require(healthMetadata && healthMetadata->schemaVersion == 2);
    Require(healthMetadata->properties.size() == 4);
    Require(reflection.FindComponent(std::type_index(typeid(WeaponComponent))).has_value());
    Require(reflection.FindByName("Health").size() == 1);
    Require(reflection.FindByCategory("Equipment").size() == 1);
    Require(reflection.FindByProperty("damage").size() == 1);
    Require(reflection.ComponentCount() == 2);
    const auto discovered = reflection.DiscoverComponents(world);
    Require(discovered.size() == 3); // Transform plus the two explicitly registered components.
    bool foundHealthPool = false;
    for (const auto& type : discovered)
        if (type.metadata && type.metadata->id == "game.health")
            foundHealthPool = type.instanceCount == 1;
    Require(foundHealthPool);

    const auto initial = reflection.GetProperty(world, soldier, "game.health", "health");
    Require(initial && std::get<std::int64_t>(*initial) == 100);

    std::string error;
    const auto before = world.GetChangeCursor();
    Require(reflection.SetProperty(world, soldier, "game.health", "health",
        ComponentPropertyValue{std::int64_t{275}}, &error));
    Require(error.empty());
    Require(world.GetComponent<HealthComponent>(soldier)->health == 275);
    Require(world.GetChangeCursor() > before);

    const auto serialized = reflection.SerializeComponent(world, soldier, "game.health", &error);
    Require(serialized.has_value());
    Require(serialized->schemaVersion == 2);
    Require(serialized->properties.size() == 3); // runtimeId is explicitly non-persistent.
    Require(serialized->properties.find("runtime_id") == serialized->properties.end());
    Require(reflection.SetProperty(world, soldier, "game.health", "health",
        ComponentPropertyValue{std::int64_t{10}}, &error));
    Require(reflection.DeserializeComponent(world, soldier, *serialized, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->health == 275);

    SerializedComponent legacy;
    legacy.typeId = "game.health";
    legacy.schemaVersion = 1;
    legacy.properties.emplace("hp", std::int64_t{42});
    legacy.properties.emplace("faction", std::string("player"));
    Require(reflection.DeserializeComponent(world, soldier, legacy, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->health == 42);
    Require(world.GetComponent<HealthComponent>(soldier)->faction == "player");

    SerializedComponent future = legacy;
    future.schemaVersion = 3;
    Require(!reflection.DeserializeComponent(world, soldier, future, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->health == 42);

    SerializedComponent unknownField = *serialized;
    unknownField.properties.emplace("unrecognized", std::int64_t{5});
    Require(!reflection.DeserializeComponent(world, soldier, unknownField, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->health == 42);

    Require(!reflection.SetProperty(world, soldier, "game.health", "health",
        ComponentPropertyValue{std::int64_t{1001}}, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->health == 275);

    Require(reflection.SetProperty(world, soldier, "game.health", "faction",
        ComponentPropertyValue{std::string("enemy")}, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->faction == "enemy");
    Require(!reflection.SetProperty(world, soldier, "game.health", "faction",
        ComponentPropertyValue{std::string("unknown")}, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->faction == "enemy");

    Require(!reflection.SetProperty(world, soldier, "game.health", "runtime_id",
        ComponentPropertyValue{std::uint64_t{99}}, &error));
    Require(world.GetComponent<HealthComponent>(soldier)->runtimeId == 7);
    Require(!reflection.SetProperty(world, soldier, "game.health", "alive",
        ComponentPropertyValue{std::string("yes")}, &error));
    Require(!reflection.SetProperty(world, soldier, "game.health", "missing",
        ComponentPropertyValue{true}, &error));

    const auto inspected = reflection.InspectEntity(world, soldier);
    Require(inspected.size() == 1);
    Require(inspected.front().metadata.id == "game.health");
    Require(inspected.front().properties.size() == 4);
    bool sawHiddenRuntimeId = false;
    bool sawUpdatedHealth = false;
    for (const auto& property : inspected.front().properties)
    {
        if (property.metadata.id == "runtime_id")
            sawHiddenRuntimeId = !property.metadata.visible && property.value.has_value();
        if (property.metadata.id == "health")
            sawUpdatedHealth = property.value && std::get<std::int64_t>(*property.value) == 275;
    }
    Require(sawHiddenRuntimeId && sawUpdatedHealth);
    Require(reflection.InspectEntity(world, 999999).empty());

    // Registry reads and discovery are safe while other threads inspect metadata.
    std::vector<std::thread> readers;
    for (int i = 0; i < 4; ++i)
        readers.emplace_back([&reflection]
        {
            for (int n = 0; n < 250; ++n)
            {
                Require(reflection.Components().size() == 2);
                Require(reflection.FindComponent("game.health").has_value());
                Require(reflection.FindByCategory("Gameplay").size() == 1);
            }
        });
    for (auto& reader : readers) reader.join();

    return 0;
}
