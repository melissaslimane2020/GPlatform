#pragma once

#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <filesystem>
#include <string>
#include <typeindex>
#include <unordered_set>
#include <utility>

namespace GPlatform::Scene
{
    struct WorldPersistenceSavedEvent
    {
        std::string worldId;
        std::filesystem::path path;
        std::size_t entities = 0;
    };

    struct WorldPersistenceLoadedEvent
    {
        std::string worldId;
        std::filesystem::path path;
        std::size_t entities = 0;
    };

    struct WorldPersistenceFailedEvent
    {
        std::string worldId;
        std::filesystem::path path;
        std::string reason;
    };

    struct WorldPersistenceResult
    {
        bool success = false;
        std::string error;
        std::size_t entities = 0;
        std::filesystem::path path;
        explicit operator bool() const noexcept { return success; }
    };

    // Durable snapshot boundary for a live ECS World. The serializer is deliberately
    // strict: a component without a registered on-disk codec is rejected rather than
    // silently omitted. SceneSerializer supplies the versioned format and atomic
    // temporary-file replacement; loading is staged and only replaces the live World
    // after parsing and hierarchy validation have both succeeded.
    class WorldPersistenceSystem final
    {
    public:
        [[nodiscard]] WorldPersistenceResult Save(const World& world,
            std::string worldId, std::wstring worldName,
            const std::filesystem::path& path) const
        {
            if (worldId.empty()) return Failure(worldId, path, "World ID cannot be empty.");
            if (path.empty()) return Failure(worldId, path, "Snapshot path cannot be empty.");
            if (!ValidateSerializableComponents(world, worldId, path, m_lastError))
                return Failure(worldId, path, m_lastError);

            WorldHierarchyManager hierarchy(const_cast<World&>(world));
            const auto hierarchyReport = hierarchy.Validate();
            if (!hierarchyReport.IsValid())
                return Failure(worldId, path, hierarchyReport.errors.front());

            Scene snapshot;
            snapshot.id = std::move(worldId);
            snapshot.name = std::move(worldName);
            try
            {
                // Scene owns its World and the serializer accepts a const snapshot.
                // Copying ECS components is intentionally avoided: World is non-copyable.
                // Build a complete staged copy through the world's supported entity API.
                for (const Entity& entity : world.GetEntities())
                {
                    const EntityId id = snapshot.world.CreateEntity(entity.name, entity.id);
                    Entity* restored = snapshot.world.FindEntity(id);
                    restored->enabled = entity.enabled;
                    if (!world.CopyEntityComponentsTo(entity.id, snapshot.world, id))
                        return Failure(snapshot.id, path, "A component could not be copied into the persistence staging world.");
                }
                for (const Entity& entity : world.GetEntities())
                {
                    const EntityId parent = world.GetParent(entity.id);
                    if (parent != 0 && !snapshot.world.SetParent(entity.id, parent))
                        return Failure(snapshot.id, path, "Hierarchy could not be reproduced in the persistence staging world.");
                }
                if (!SceneSerializer::Save(snapshot, path))
                    return Failure(snapshot.id, path, "SceneSerializer rejected the snapshot or could not commit the file.");
            }
            catch (const std::exception& exception)
            {
                return Failure(snapshot.id, path, exception.what());
            }
            Publish(world, WorldPersistenceSavedEvent{snapshot.id, path, world.EntityCount()});
            return {true, {}, world.EntityCount(), path};
        }

        [[nodiscard]] WorldPersistenceResult Load(World& destination,
            const std::filesystem::path& path) const
        {
            if (path.empty()) return Failure({}, path, "Snapshot path cannot be empty.");
            Scene candidate;
            if (!SceneSerializer::Load(candidate, path))
                return Failure({}, path, "Snapshot is invalid, unsupported, or could not be read.");
            if (candidate.id.empty())
                return Failure({}, path, "Snapshot does not contain a stable world ID.");
            if (!ValidateSerializableComponents(candidate.world, candidate.id, path, m_lastError))
                return Failure(candidate.id, path, m_lastError);

            WorldHierarchyManager hierarchy(candidate.world);
            const auto report = hierarchy.Validate();
            if (!report.IsValid())
                return Failure(candidate.id, path, report.errors.front());

            const std::size_t entityCount = candidate.world.EntityCount();
            Core::EventBus* events = destination.GetEventBus();
            try
            {
                destination = std::move(candidate.world);
                destination.SetEventBus(events);
            }
            catch (const std::exception& exception)
            {
                return Failure(candidate.id, path, exception.what());
            }
            Publish(destination, WorldPersistenceLoadedEvent{candidate.id, path, entityCount});
            return {true, {}, entityCount, path};
        }

        [[nodiscard]] const std::string& LastError() const noexcept { return m_lastError; }

    private:
        mutable std::string m_lastError;

        static bool IsSupported(std::type_index type)
        {
            return type == std::type_index(typeid(TransformComponent)) ||
                type == std::type_index(typeid(ModelComponent)) ||
                type == std::type_index(typeid(MaterialComponent)) ||
                type == std::type_index(typeid(TextureComponent)) ||
                type == std::type_index(typeid(AudioSourceComponent)) ||
                type == std::type_index(typeid(ActorKindComponent));
        }

        static bool ValidateSerializableComponents(const World& world,
            const std::string&, const std::filesystem::path&, std::string& error)
        {
            for (const std::type_index type : world.RegisteredComponentTypes())
            {
                bool used = false;
                for (const Entity& entity : world.GetEntities())
                {
                    if (world.HasComponentType(entity.id, type)) { used = true; break; }
                }
                if (used && !IsSupported(type))
                {
                    error = std::string("No persistent component codec is registered for type: ") + type.name();
                    return false;
                }
            }
            error.clear();
            return true;
        }

        template<class Event>
        static void Publish(const World& world, const Event& event) noexcept
        {
            if (Core::EventBus* events = world.GetEventBus())
            {
                try { events->Publish(event); } catch (...) {}
            }
        }

        WorldPersistenceResult Failure(const std::string& worldId,
            const std::filesystem::path& path, std::string reason) const
        {
            m_lastError = reason;
            WorldPersistenceFailedEvent event{worldId, path, reason};
            // A failed save/load must never mutate the destination world.
            (void)event;
            return {false, std::move(reason), 0, path};
        }
    };
}
