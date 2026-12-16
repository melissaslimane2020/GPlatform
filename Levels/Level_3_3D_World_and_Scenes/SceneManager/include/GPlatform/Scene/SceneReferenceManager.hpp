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
        friend bool operator==(const SceneEntityReference&, const SceneEntityReference&) = default;
    };

    struct SceneReferenceValidation
    {
        std::size_t valid = 0;
        std::vector<std::string> unresolvedReferenceIds;
        [[nodiscard]] bool IsValid() const noexcept { return unresolvedReferenceIds.empty(); }
    };

    // Owns stable, cross-scene entity links. It never owns scenes or worlds: the
    // resolver is supplied by SceneManager and is consulted on every operation,
    // so scene replacement/instance destruction cannot leave cached Entity* values.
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

            const auto duplicate = std::find_if(m_references.begin(), m_references.end(),
                [&](const SceneEntityReference& reference) {
                    return reference.sourceSceneId == sourceSceneId &&
                        reference.sourceEntityId == sourceEntityId &&
                        reference.targetSceneId == targetSceneId &&
                        reference.targetEntityId == targetEntityId &&
                        reference.purpose == purpose;
                });
            if (duplicate != m_references.end())
                return Fail("An equivalent scene reference already exists.", error);

            m_references.push_back({Core::NewGuid(), sourceSceneId, sourceEntityId,
                targetSceneId, targetEntityId, strength, std::move(purpose)});
            ClearError(error);
            return true;
        }

        [[nodiscard]] bool Remove(const std::string& referenceId) noexcept
        {
            const auto oldSize = m_references.size();
            std::erase_if(m_references, [&](const SceneEntityReference& reference) {
                return reference.id == referenceId;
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

        // Strong incoming references protect a target from accidental deletion.
        // Weak references never block deletion and can be pruned explicitly.
        [[nodiscard]] bool CanDeleteTarget(const std::string& sceneId, EntityId entityId,
            std::vector<std::string>* blockingReferenceIds = nullptr) const
        {
            if (blockingReferenceIds) blockingReferenceIds->clear();
            bool allowed = true;
            for (const auto& reference : m_references)
            {
                if (reference.targetSceneId != sceneId || reference.targetEntityId != entityId ||
                    reference.strength != SceneReferenceStrength::Strong) continue;
                if (Resolve(reference)) continue; // stale links do not protect a non-existent target
                allowed = false;
                if (blockingReferenceIds) blockingReferenceIds->push_back(reference.id);
            }
            return allowed;
        }

        // Enforced deletion path: strong incoming links reject the operation;
        // successful deletion removes every edge touching the destroyed entity.
        [[nodiscard]] bool DestroyEntity(const std::string& sceneId, EntityId entityId,
            std::string* error = nullptr)
        {
            World* world = ResolveWorld(sceneId);
            if (!world || !world->FindEntity(entityId))
                return Fail("Cannot destroy an entity that is not present in the requested scene.", error);
            std::vector<std::string> blockers;
            if (!CanDeleteTarget(sceneId, entityId, &blockers))
                return Fail("Entity deletion is blocked by one or more live strong scene references.", error);
            if (!world->DestroyEntity(entityId))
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
            return source && source->FindEntity(reference.sourceEntityId) &&
                target && target->FindEntity(reference.targetEntityId);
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

        // Drop only stale links; live references are retained unchanged.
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
