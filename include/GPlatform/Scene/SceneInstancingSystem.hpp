#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/WorldHierarchyManager.hpp"

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct SceneInstanceCreatedEvent
    {
        std::string instanceId;
        std::string templateId;
        std::size_t entityCount = 0;
    };

    struct SceneInstanceDestroyedEvent
    {
        std::string instanceId;
        std::string templateId;
    };

    struct SceneInstanceFailedEvent
    {
        std::string sourceId;
        std::string error;
    };

    // Owns reusable scene templates and independent runtime/editor scene copies.
    // All operations are owner-thread operations; each instance owns a distinct
    // World, entity IDs, component storage, hierarchy and Scene identity.
    class SceneInstancingSystem final
    {
    public:
        SceneInstancingSystem() = default;
        SceneInstancingSystem(const SceneInstancingSystem&) = delete;
        SceneInstancingSystem& operator=(const SceneInstancingSystem&) = delete;

        void SetEventBus(Core::EventBus* events) noexcept
        {
            m_events = events;
            for (auto& [id, instance] : m_instances)
            {
                (void)id;
                instance.scene->world.SetEventBus(events);
            }
        }

        [[nodiscard]] bool RegisterTemplate(const std::string& templateId,
            const Scene& source, std::string* error = nullptr)
        {
            if (templateId.empty())
                return Fail(templateId, "Scene template ID cannot be empty.", error);
            if (m_templates.find(templateId) != m_templates.end())
                return Fail(templateId, "Scene template ID is already registered.", error);

            auto snapshot = CloneScene(source, templateId, error);
            if (!snapshot) return false;
            snapshot->id = templateId;
            snapshot->name = source.name;
            snapshot->dirty = false;
            m_templates.emplace(templateId, std::move(snapshot));
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool ReplaceTemplate(const std::string& templateId,
            const Scene& source, std::string* error = nullptr)
        {
            if (templateId.empty())
                return Fail(templateId, "Scene template ID cannot be empty.", error);
            auto snapshot = CloneScene(source, templateId, error);
            if (!snapshot) return false;
            snapshot->id = templateId;
            snapshot->name = source.name;
            snapshot->dirty = false;
            m_templates.insert_or_assign(templateId, std::move(snapshot));
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool UnregisterTemplate(const std::string& templateId) noexcept
        {
            return m_templates.erase(templateId) != 0;
        }

        [[nodiscard]] bool HasTemplate(const std::string& templateId) const noexcept
        {
            return m_templates.find(templateId) != m_templates.end();
        }

        [[nodiscard]] const Scene* GetTemplate(const std::string& templateId) const noexcept
        {
            const auto found = m_templates.find(templateId);
            return found == m_templates.end() ? nullptr : found->second.get();
        }

        [[nodiscard]] bool InstantiateTemplate(const std::string& templateId,
            std::string& instanceId, std::string* error = nullptr)
        {
            const auto found = m_templates.find(templateId);
            if (found == m_templates.end())
                return Fail(templateId, "Scene template is not registered.", error);
            return InstantiateFrom(*found->second, templateId, instanceId, error);
        }

        [[nodiscard]] bool Instantiate(const Scene& source,
            std::string& instanceId, std::string* error = nullptr)
        {
            return InstantiateFrom(source, {}, instanceId, error);
        }

        [[nodiscard]] Scene* GetInstance(const std::string& instanceId) noexcept
        {
            const auto found = m_instances.find(instanceId);
            return found == m_instances.end() ? nullptr : found->second.scene.get();
        }

        [[nodiscard]] const Scene* GetInstance(const std::string& instanceId) const noexcept
        {
            const auto found = m_instances.find(instanceId);
            return found == m_instances.end() ? nullptr : found->second.scene.get();
        }

        [[nodiscard]] const std::string* GetInstanceTemplateId(
            const std::string& instanceId) const noexcept
        {
            const auto found = m_instances.find(instanceId);
            return found == m_instances.end() ? nullptr : &found->second.templateId;
        }

        [[nodiscard]] bool DestroyInstance(const std::string& instanceId)
        {
            const auto found = m_instances.find(instanceId);
            if (found == m_instances.end()) return false;
            const std::string templateId = found->second.templateId;
            m_instances.erase(found); // Releases the entire instance World and its components.
            Publish(SceneInstanceDestroyedEvent{instanceId, templateId});
            return true;
        }

        [[nodiscard]] std::size_t InstanceCount() const noexcept { return m_instances.size(); }
        [[nodiscard]] std::size_t TemplateCount() const noexcept { return m_templates.size(); }

        void ClearInstances()
        {
            while (!m_instances.empty())
                (void)DestroyInstance(m_instances.begin()->first);
        }

    private:
        struct InstanceRecord
        {
            std::string templateId;
            std::unique_ptr<Scene> scene;
        };

        Core::EventBus* m_events = nullptr;
        std::map<std::string, std::unique_ptr<Scene>> m_templates;
        std::map<std::string, InstanceRecord> m_instances;

        static void ClearError(std::string* error)
        {
            if (error) error->clear();
        }

        bool Fail(const std::string& sourceId, std::string reason,
            std::string* error) const
        {
            if (error) *error = reason;
            if (m_events)
            {
                try { m_events->Publish(SceneInstanceFailedEvent{sourceId, std::move(reason)}); }
                catch (...) {}
            }
            return false;
        }

        template<class Event>
        void Publish(const Event& event) const noexcept
        {
            if (!m_events) return;
            try { m_events->Publish(event); } catch (...) {}
        }

        [[nodiscard]] static std::unique_ptr<Scene> CloneScene(
            const Scene& source, const std::string& identity, std::string* error)
        {
            auto candidate = std::make_unique<Scene>();
            try
            {
                candidate->id = Core::NewGuid();
                candidate->name = source.name + L" (Instance)";
                candidate->dirty = true;
                const auto& sourceEntities = source.world.GetEntities();
                candidate->world.ReserveEntities(sourceEntities.size());

                std::map<EntityId, EntityId> remap;
                for (const Entity& sourceEntity : sourceEntities)
                {
                    const EntityId newId = candidate->world.CreateEntity(sourceEntity.name);
                    Entity* created = candidate->world.FindEntity(newId);
                    if (!created)
                    {
                        if (error) *error = "Failed to allocate a cloned scene entity.";
                        return nullptr;
                    }
                    created->enabled = sourceEntity.enabled;
                    remap.emplace(sourceEntity.id, newId);
                }

                for (const Entity& sourceEntity : sourceEntities)
                {
                    const EntityId destinationId = remap.at(sourceEntity.id);
                    if (!source.world.CopyEntityComponentsTo(
                        sourceEntity.id, candidate->world, destinationId))
                    {
                        if (error)
                            *error = "Scene clone rejected a non-copyable component on entity '" +
                                sourceEntity.name + "'.";
                        return nullptr;
                    }
                }

                // Rebuild the complete parent graph using the new IDs, preserving
                // sibling order and leaving the source hierarchy untouched.
                for (const Entity& sourceEntity : sourceEntities)
                {
                    const EntityId sourceParent = source.world.GetParent(sourceEntity.id);
                    if (sourceParent == 0) continue;
                    const auto parent = remap.find(sourceParent);
                    if (parent == remap.end() ||
                        !candidate->world.SetParent(remap.at(sourceEntity.id), parent->second))
                    {
                        if (error) *error = "Scene clone could not reproduce its hierarchy.";
                        return nullptr;
                    }
                    const std::size_t sibling = source.world.GetSiblingIndex(sourceEntity.id);
                    if (sibling != static_cast<std::size_t>(-1) &&
                        !candidate->world.SetSiblingIndex(remap.at(sourceEntity.id), sibling))
                    {
                        if (error) *error = "Scene clone could not preserve hierarchy sibling order.";
                        return nullptr;
                    }
                }

                WorldHierarchyManager hierarchy(candidate->world);
                const auto report = hierarchy.Validate();
                if (!report.IsValid())
                {
                    if (error) *error = report.errors.empty()
                        ? "Cloned scene hierarchy validation failed." : report.errors.front();
                    return nullptr;
                }
                if (error) error->clear();
                (void)identity;
                return candidate;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return nullptr;
            }
            catch (...)
            {
                if (error) *error = "Unknown failure while cloning scene data.";
                return nullptr;
            }
        }

        [[nodiscard]] bool InstantiateFrom(const Scene& source,
            const std::string& templateId, std::string& instanceId, std::string* error)
        {
            auto copy = CloneScene(source, templateId, error);
            if (!copy)
            {
                instanceId.clear();
                Publish(SceneInstanceFailedEvent{templateId, error ? *error : "Scene clone failed."});
                return false;
            }

            const std::string id = copy->id;
            const std::size_t entities = copy->world.EntityCount();
            copy->world.SetEventBus(m_events);
            InstanceRecord record{templateId, std::move(copy)};
            const auto [position, inserted] = m_instances.emplace(id, std::move(record));
            if (!inserted)
            {
                instanceId.clear();
                return Fail(templateId, "Generated scene instance ID collided with an existing instance.", error);
            }
            (void)position;
            instanceId = id;
            ClearError(error);
            Publish(SceneInstanceCreatedEvent{id, templateId, entities});
            return true;
        }
    };
}
