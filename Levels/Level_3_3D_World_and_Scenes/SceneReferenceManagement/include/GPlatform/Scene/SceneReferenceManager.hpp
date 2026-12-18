#pragma once

#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/Scene.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    enum class SceneReferenceStrength : std::uint8_t { Weak, Strong };

    struct SceneEntityReference
    {
        std::string id;
        std::string sourceSceneId;
        EntityId sourceEntityId = 0;
        std::string targetSceneId;
        EntityId targetEntityId = 0;
        SceneReferenceStrength strength = SceneReferenceStrength::Weak;
        std::string purpose;
        // Bind logical IDs to the exact World and entity generation captured at insertion.
        EntityHandle sourceHandle{};
        EntityHandle targetHandle{};
        friend bool operator==(const SceneEntityReference&, const SceneEntityReference&) = default;
    };

    struct SceneReferenceValidation
    {
        std::size_t valid = 0;
        std::vector<std::string> unresolvedReferenceIds;
        [[nodiscard]] bool IsValid() const noexcept { return unresolvedReferenceIds.empty(); }
    };

    // Owns cross-scene links, never scenes or Worlds. Resolution always consults
    // the injected resolver and validates the captured endpoint handles.
    class SceneReferenceManager final
    {
    public:
        using WorldResolver = std::function<World*(const std::string& sceneId)>;

        void SetWorldResolver(WorldResolver resolver) { m_resolver = std::move(resolver); }

        [[nodiscard]] bool Add(const std::string& sourceSceneId, EntityId sourceEntityId,
            const std::string& targetSceneId, EntityId targetEntityId,
            SceneReferenceStrength strength = SceneReferenceStrength::Weak,
            std::string purpose = {}, std::string* error = nullptr)
        {
            if (sourceSceneId.empty() || targetSceneId.empty() ||
                sourceEntityId == 0 || targetEntityId == 0)
                return Fail("A scene reference requires non-empty scene IDs and entity IDs.", error);

            World* sourceWorld = ResolveWorld(sourceSceneId);
            World* targetWorld = ResolveWorld(targetSceneId);
            if (!sourceWorld || !sourceWorld->FindEntity(sourceEntityId))
                return Fail("Scene reference source does not resolve to a live entity.", error);
            if (!targetWorld || !targetWorld->FindEntity(targetEntityId))
                return Fail("Scene reference target does not resolve to a live entity.", error);

            const EntityHandle sourceHandle = sourceWorld->GetHandle(sourceEntityId);
            const EntityHandle targetHandle = targetWorld->GetHandle(targetEntityId);
            if (!sourceWorld->IsAlive(sourceHandle))
                return Fail("Scene reference source identity is stale.", error);
            if (!targetWorld->IsAlive(targetHandle))
                return Fail("Scene reference target identity is stale.", error);

            const auto duplicate = std::find_if(m_references.begin(), m_references.end(),
                [&](const SceneEntityReference& reference) {
                    return reference.sourceSceneId == sourceSceneId &&
                        reference.sourceEntityId == sourceEntityId &&
                        reference.targetSceneId == targetSceneId &&
                        reference.targetEntityId == targetEntityId &&
                        reference.purpose == purpose &&
                        reference.sourceHandle == sourceHandle &&
                        reference.targetHandle == targetHandle;
                });
            if (duplicate != m_references.end())
                return Fail("An equivalent scene reference already exists.", error);

            SceneEntityReference reference;
            reference.id = Core::NewGuid();
            reference.sourceSceneId = sourceSceneId;
            reference.sourceEntityId = sourceEntityId;
            reference.targetSceneId = targetSceneId;
            reference.targetEntityId = targetEntityId;
            reference.strength = strength;
            reference.purpose = std::move(purpose);
            reference.sourceHandle = sourceHandle;
            reference.targetHandle = targetHandle;
            m_references.push_back(std::move(reference));
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool Remove(const std::string& referenceId) noexcept
        {
            // The caller may pass an ID obtained from All()/Find(); copy it before
            // erase_if compacts the vector so the comparison never aliases storage
            // that the erase operation is mutating.
            const std::string stableId = referenceId;
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return reference.id == stableId;
            });
            return oldSize != m_references.size();
        }

        [[nodiscard]] std::size_t RemoveAllFrom(const std::string& sceneId, EntityId entityId)
        {
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return reference.sourceSceneId == sceneId && reference.sourceEntityId == entityId;
            });
            return oldSize - m_references.size();
        }

        [[nodiscard]] std::size_t RemoveAllTo(const std::string& sceneId, EntityId entityId)
        {
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return reference.targetSceneId == sceneId && reference.targetEntityId == entityId;
            });
            return oldSize - m_references.size();
        }

        // Call before a scene is permanently removed from its owner's registry.
        // Both inbound and outbound links are removed; scene ownership stays external.
        [[nodiscard]] std::size_t RemoveAllForScene(const std::string& sceneId)
        {
            if (sceneId.empty()) return 0;
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return reference.sourceSceneId == sceneId || reference.targetSceneId == sceneId;
            });
            return oldSize - m_references.size();
        }

        // A live strong source protects only the exact target instance captured by
        // the reference. Stale sources do not protect targets; stale targets from a
        // replaced World cannot block deletion of the replacement entity.
        [[nodiscard]] bool CanDeleteTarget(const std::string& sceneId, EntityId entityId,
            std::vector<std::string>* blockingReferenceIds = nullptr) const
        {
            if (blockingReferenceIds) blockingReferenceIds->clear();
            World* targetWorld = ResolveWorld(sceneId);
            if (!targetWorld) return true;
            const EntityHandle targetHandle = targetWorld->GetHandle(entityId);
            if (!targetWorld->IsAlive(targetHandle)) return true;

            bool allowed = true;
            for (const auto& reference : m_references)
            {
                if (reference.targetSceneId != sceneId ||
                    reference.targetEntityId != entityId ||
                    reference.targetHandle != targetHandle ||
                    reference.strength != SceneReferenceStrength::Strong)
                    continue;

                World* sourceWorld = ResolveWorld(reference.sourceSceneId);
                if (!sourceWorld || !sourceWorld->IsAlive(reference.sourceHandle))
                    continue;

                allowed = false;
                if (blockingReferenceIds) blockingReferenceIds->push_back(reference.id);
            }
            return allowed;
        }

        // Enforced deletion path: live strong incoming links reject deletion;
        // successful destruction removes every edge touching the deleted entity.
        [[nodiscard]] bool DestroyEntity(const std::string& sceneId, EntityId entityId,
            std::string* error = nullptr)
        {
            World* world = ResolveWorld(sceneId);
            if (!world) return Fail("Cannot destroy an entity in an unresolved scene.", error);
            const EntityHandle handle = world->GetHandle(entityId);
            if (!world->IsAlive(handle))
                return Fail("Cannot destroy an entity that is not present in the requested scene.", error);

            std::vector<std::string> blockers;
            if (!CanDeleteTarget(sceneId, entityId, &blockers))
                return Fail("Entity deletion is blocked by one or more live strong scene references.", error);
            if (!world->DestroyEntity(handle))
                return Fail("The owning World rejected entity destruction.", error);

            (void)RemoveAllFrom(sceneId, entityId);
            (void)RemoveAllTo(sceneId, entityId);
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool Resolve(const SceneEntityReference& reference) const noexcept
        {
            World* source = ResolveWorld(reference.sourceSceneId);
            World* target = ResolveWorld(reference.targetSceneId);
            return source && target &&
                reference.sourceHandle.id == reference.sourceEntityId &&
                reference.targetHandle.id == reference.targetEntityId &&
                source->IsAlive(reference.sourceHandle) &&
                target->IsAlive(reference.targetHandle);
        }

        [[nodiscard]] const SceneEntityReference* Find(const std::string& referenceId) const noexcept
        {
            const auto found = std::find_if(m_references.begin(), m_references.end(),
                [&](const SceneEntityReference& reference) { return reference.id == referenceId; });
            return found == m_references.end() ? nullptr : &*found;
        }

        [[nodiscard]] std::vector<SceneEntityReference> Outgoing(
            const std::string& sceneId, EntityId entityId) const
        {
            return Filter([&](const SceneEntityReference& reference) {
                return reference.sourceSceneId == sceneId && reference.sourceEntityId == entityId;
            });
        }

        [[nodiscard]] std::vector<SceneEntityReference> Incoming(
            const std::string& sceneId, EntityId entityId) const
        {
            return Filter([&](const SceneEntityReference& reference) {
                return reference.targetSceneId == sceneId && reference.targetEntityId == entityId;
            });
        }

        [[nodiscard]] SceneReferenceValidation ValidateAll() const
        {
            SceneReferenceValidation result;
            for (const auto& reference : m_references)
            {
                if (Resolve(reference)) ++result.valid;
                else result.unresolvedReferenceIds.push_back(reference.id);
            }
            return result;
        }

        [[nodiscard]] std::size_t PruneUnresolved()
        {
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return !Resolve(reference);
            });
            return oldSize - m_references.size();
        }

        [[nodiscard]] const std::vector<SceneEntityReference>& All() const noexcept
        {
            return m_references;
        }

        [[nodiscard]] std::size_t Size() const noexcept { return m_references.size(); }

    private:
        WorldResolver m_resolver;
        std::vector<SceneEntityReference> m_references;

        [[nodiscard]] World* ResolveWorld(const std::string& sceneId) const noexcept
        {
            if (!m_resolver) return nullptr;
            try { return m_resolver(sceneId); } catch (...) { return nullptr; }
        }

        static void ClearError(std::string* error) { if (error) error->clear(); }
        static bool Fail(const char* message, std::string* error)
        {
            if (error) *error = message;
            return false;
        }

        template<class Predicate>
        [[nodiscard]] std::vector<SceneEntityReference> Filter(Predicate predicate) const
        {
            std::vector<SceneEntityReference> result;
            for (const auto& reference : m_references)
                if (predicate(reference)) result.push_back(reference);
            return result;
        }
    };
}
