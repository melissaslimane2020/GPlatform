#pragma once

#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    // Strong state rollback for the mutations currently supported by
    // SceneCommandProcessor. Commands only rename/transform the active entity
    // and create entities, so the transaction records that entity plus every
    // entity created by the batch. The transaction is owner-thread only.
    class SceneCommandExecutionTransaction final
    {
    public:
        explicit SceneCommandExecutionTransaction(Scene& scene, EntityId initialTarget)
            : m_scene(scene), m_initialDirty(scene.dirty),
              m_initialTarget(initialTarget)
        {
            m_createdEntities.reserve(256);
            if (const Entity* entity = scene.world.FindEntity(initialTarget))
            {
                m_hadInitialEntity = true;
                m_initialName = entity->name;
                if (const auto* transform =
                    scene.world.GetComponent<TransformComponent>(initialTarget))
                {
                    m_hadInitialTransform = true;
                    m_initialTransform = *transform;
                }
            }
        }

        SceneCommandExecutionTransaction(const SceneCommandExecutionTransaction&) = delete;
        SceneCommandExecutionTransaction& operator=(const SceneCommandExecutionTransaction&) = delete;

        ~SceneCommandExecutionTransaction() noexcept
        {
            if (!m_committed) Rollback();
        }

        void TrackCreated(EntityId entity)
        {
            if (entity == 0 || !m_scene.world.FindEntity(entity))
                throw std::runtime_error("Command transaction cannot track an invalid created entity.");
            m_createdEntities.push_back(entity);
        }

        void Commit() noexcept { m_committed = true; }

        void Rollback() noexcept
        {
            if (m_committed) return;

            // Remove newly created entities first, in reverse creation order.
            for (auto it = m_createdEntities.rbegin(); it != m_createdEntities.rend(); ++it)
            {
                try { (void)m_scene.world.DestroyEntity(*it); }
                catch (...) {}
            }
            m_createdEntities.clear();

            if (m_hadInitialEntity)
            {
                if (Entity* entity = m_scene.world.FindEntity(m_initialTarget))
                {
                    try
                    {
                        entity->name = m_initialName;
                        m_scene.world.NotifyEntityChanged(m_initialTarget);
                    }
                    catch (...) {}

                    try
                    {
                        if (m_hadInitialTransform)
                        {
                            if (auto* transform =
                                m_scene.world.GetComponent<TransformComponent>(m_initialTarget))
                                *transform = m_initialTransform;
                            else
                                m_scene.world.AddComponent<TransformComponent>(
                                    m_initialTarget, m_initialTransform);
                            m_scene.world.NotifyComponentChanged<TransformComponent>(m_initialTarget);
                        }
                        else if (m_scene.world.HasComponent<TransformComponent>(m_initialTarget))
                        {
                            (void)m_scene.world.RemoveComponent<TransformComponent>(m_initialTarget);
                        }
                    }
                    catch (...) {}
                }
            }
            m_scene.dirty = m_initialDirty;
            m_committed = true;
        }

    private:
        Scene& m_scene;
        bool m_initialDirty = false;
        EntityId m_initialTarget = 0;
        bool m_hadInitialEntity = false;
        std::string m_initialName;
        bool m_hadInitialTransform = false;
        TransformComponent m_initialTransform{};
        std::vector<EntityId> m_createdEntities;
        bool m_committed = false;
    };
}
