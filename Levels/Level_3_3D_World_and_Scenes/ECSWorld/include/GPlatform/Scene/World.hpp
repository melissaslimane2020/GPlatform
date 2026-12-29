#pragma once
#include "GPlatform/Events/EventBus.hpp"
#include "GPlatform/Project/AssetReference.hpp"
#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <deque>
#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    using EntityId = std::uint64_t;

    struct EntityHandle
    {
        EntityId id = 0;
        std::uint32_t generation = 0;
        std::uint64_t world = 0;
        [[nodiscard]] explicit operator bool() const noexcept { return id != 0 && generation != 0 && world != 0; }
        friend bool operator==(const EntityHandle&, const EntityHandle&) = default;
    };

    struct ModelComponent
    {
        std::string assetGuid;
        Project::AssetReference assetReference;
    };
    struct MaterialComponent
    {
        std::string assetGuid;
        Project::AssetReference assetReference;
    };
    struct TextureComponent
    {
        std::string assetGuid;
        Project::AssetReference assetReference;
    };

    // Serialized per-entity audio source settings. sourceId is stable within its
    // owning entity; assetGuid identifies the imported Audio asset independently
    // of its filename or display name.
    struct AudioSourceSettings
    {
        std::string sourceId;
        std::string displayName;
        std::string assetGuid;
        std::string bus = "Master";
        float volume = 1.0f;
        float pitch = 1.0f;
        bool looping = false;
        bool stream = false;
        bool spatialized = false; // Retained for loading older scene versions.
        float spatialBlend = 0.65f;
        std::array<float, 3> localPosition{0.0f, 0.0f, 0.0f};
        float minDistance = 1.0f;
        float maxDistance = 100.0f;
        float dopplerFactor = 1.0f;
        float priority = 1.0f;
        bool playOnAwake = true;
        Project::AssetReference assetReference;
    };

    struct AudioSourceComponent
    {
        std::vector<AudioSourceSettings> sources;
    };

    struct Entity
    {
        EntityId id = 0;
        std::string name;
        bool enabled = true;
    };

    enum class ActorKind : std::uint8_t { Character, Animal, Vehicle };

    // Classification is explicit: generic scene entities are not implicitly actors.
    struct ActorKindComponent { ActorKind kind = ActorKind::Character; };
    struct ActorClassifiedEvent { EntityId entity; ActorKind kind; };
    struct ActorUnclassifiedEvent { EntityId entity; ActorKind kind; };
    struct ActorDestroyedEvent { EntityId entity; ActorKind kind; };
    struct ActorMovementStartedEvent { EntityId entity; ActorKind kind; };
    struct ActorMovementStoppedEvent { EntityId entity; ActorKind kind; };
    struct ActorPositionChangedEvent
    {
        EntityId entity;
        ActorKind kind;
        std::array<float, 3> previousPosition{};
        std::array<float, 3> position{};
    };

    struct EntityCreatedEvent { EntityId id; std::string name; };
    struct EntityDestroyedEvent { EntityId id; };
    struct EntityUpdatedEvent { EntityId id; };
    struct ComponentChangedEvent { EntityId entity; std::type_index component; bool added; };
    enum class ComponentLifecycleAction : std::uint8_t { Created, Updated, Destroyed };
    struct ComponentLifecycleEvent
    {
        EntityId entity = 0;
        EntityHandle handle{};
        std::type_index component{typeid(void)};
        ComponentLifecycleAction action = ComponentLifecycleAction::Created;
    };

    enum class WorldChangeKind : std::uint8_t
    {
        EntityCreated, EntityUpdated, EntityDestroyed,
        ComponentCreated, ComponentUpdated, ComponentDestroyed
    };

    struct WorldChangeRecord
    {
        std::uint64_t sequence = 0;
        EntityHandle entity{};
        WorldChangeKind kind = WorldChangeKind::EntityUpdated;
        std::type_index component{typeid(void)};
    };

    struct WorldChangeBatch
    {
        std::vector<WorldChangeRecord> changes;
        std::uint64_t nextCursor = 0;
        bool complete = true;
    };

    class World final
    {
        struct PoolBase
        {
            virtual ~PoolBase() = default;
            virtual void Erase(EntityId id) = 0;
            [[nodiscard]] virtual bool Contains(EntityId id) const noexcept = 0;
            [[nodiscard]] virtual bool CanCopy(EntityId id) const noexcept = 0;
            [[nodiscard]] virtual std::type_index Type() const noexcept = 0;
            [[nodiscard]] virtual bool CopyTo(EntityId sourceId, World& destination, EntityId destinationId) const = 0;
        };

        template<class T>
        struct ComponentPool final : PoolBase
        {
            // Sparse index maps EntityId -> dense row. Dense arrays keep component
            // values contiguous and make iteration/cache locality predictable.
            static constexpr std::size_t InvalidIndex = std::numeric_limits<std::size_t>::max();
            std::vector<std::size_t> sparse;
            std::vector<EntityId> denseEntities;
            std::vector<T> denseValues;

            [[nodiscard]] bool Contains(EntityId id) const noexcept override
            {
                if (id >= sparse.size()) return false;
                const auto index = sparse[static_cast<std::size_t>(id)];
                return index != InvalidIndex && index < denseEntities.size()
                    && denseEntities[index] == id;
            }
            [[nodiscard]] T* Find(EntityId id) noexcept
            {
                return Contains(id) ? &denseValues[sparse[static_cast<std::size_t>(id)]] : nullptr;
            }
            [[nodiscard]] const T* Find(EntityId id) const noexcept
            {
                return Contains(id) ? &denseValues[sparse[static_cast<std::size_t>(id)]] : nullptr;
            }
            template<class... Args> T& InsertOrAssign(EntityId id, Args&&... args)
            {
                static_assert(std::is_move_constructible_v<T> && std::is_move_assignable_v<T>,
                    "Sparse-set components must be move-constructible and move-assignable");
                if (T* existing = Find(id))
                {
                    *existing = T(std::forward<Args>(args)...);
                    return *existing;
                }
                if (id >= static_cast<EntityId>(sparse.max_size()))
                    throw std::length_error("Entity ID exceeds sparse component index capacity");
                const auto sparseIndex = static_cast<std::size_t>(id);
                if (sparseIndex >= sparse.size()) sparse.resize(sparseIndex + 1, InvalidIndex);
                const auto denseIndex = denseEntities.size();
                denseEntities.push_back(id);
                try
                {
                    denseValues.emplace_back(std::forward<Args>(args)...);
                }
                catch (...)
                {
                    denseEntities.pop_back();
                    throw;
                }
                sparse[sparseIndex] = denseIndex;
                return denseValues.back();
            }
            void Erase(EntityId id) override
            {
                if (!Contains(id)) return;
                const auto index = sparse[static_cast<std::size_t>(id)];
                const auto last = denseEntities.size() - 1;
                sparse[static_cast<std::size_t>(id)] = InvalidIndex;
                if (index != last)
                {
                    const EntityId movedId = denseEntities[last];
                    denseEntities[index] = movedId;
                    denseValues[index] = std::move(denseValues[last]);
                    sparse[static_cast<std::size_t>(movedId)] = index;
                }
                denseEntities.pop_back();
                denseValues.pop_back();
            }
            [[nodiscard]] std::size_t Size() const noexcept { return denseValues.size(); }
            void Reserve(std::size_t count)
            {
                denseEntities.reserve(count);
                denseValues.reserve(count);
            }
            [[nodiscard]] std::type_index Type() const noexcept override { return std::type_index(typeid(T)); }
            [[nodiscard]] bool CanCopy(EntityId id) const noexcept override
            {
                return !Contains(id) || (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>);
            }
            [[nodiscard]] bool CopyTo(EntityId sourceId, World& destination, EntityId destinationId) const override
            {
                const T* found = Find(sourceId);
                if (!found) return true;
                if constexpr (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>)
                {
                    const T componentCopy(*found);
                    destination.AddComponent<T>(destinationId, componentCopy);
                    return true;
                }
                return false;
            }
        };

    public:
        // Runtime-composable entity query. Required/excluded component sets prune
        // whole archetypes; predicates then evaluate only entities in matching sets.
        class EntityQuery
        {
        public:
            explicit EntityQuery(World& world) : m_world(&world) {}

            template<class T> EntityQuery& With()
            {
                AddType(m_required, std::type_index(typeid(T)));
                return *this;
            }
            template<class T> EntityQuery& Without()
            {
                AddType(m_excluded, std::type_index(typeid(T)));
                return *this;
            }
            template<class T, class Predicate> EntityQuery& Where(Predicate predicate)
            {
                With<T>();
                m_predicates.emplace_back(
                    [world = m_world, predicate = std::move(predicate)](EntityId id) mutable
                    {
                        const T* component = static_cast<const World&>(*world).GetComponent<T>(id);
                        return component && std::invoke(predicate, *component);
                    });
                return *this;
            }
            template<class Predicate> EntityQuery& WhereEntity(Predicate predicate)
            {
                m_predicates.emplace_back(
                    [world = m_world, predicate = std::move(predicate)](EntityId id) mutable
                    {
                        const Entity* entity = static_cast<const World&>(*world).FindEntity(id);
                        return entity && std::invoke(predicate, *entity);
                    });
                return *this;
            }

            // The candidate set is fixed at entry: entities created by callbacks are
            // deferred to the next pass, while destroyed or no-longer-matching entities
            // are skipped after revalidation immediately before callback invocation.
            template<class Function> std::size_t Each(Function&& function) const
            {
                if (!m_world || HasContradiction()) return 0;
                // Snapshot IDs before invoking user code. Callbacks may migrate entities,
                // erase the last member of an archetype, or create a new archetype.
                std::vector<EntityId> candidates;
                for (const auto& [signature, ids] : m_world->m_archetypes)
                {
                    if (!MatchesSignature(signature)) continue;
                    candidates.insert(candidates.end(), ids.begin(), ids.end());
                }

                std::size_t matched = 0;
                for (const EntityId id : candidates)
                {
                    if (!m_world->FindEntity(id)) continue;
                    const auto current = m_world->m_entityArchetypes.find(id);
                    if (current == m_world->m_entityArchetypes.end()
                        || !MatchesSignature(current->second)) continue;

                    bool accepted = true;
                    for (const auto& predicate : m_predicates)
                        if (!predicate(id)) { accepted = false; break; }
                    if (!accepted) continue;

                    std::invoke(function, id);
                    ++matched;
                }
                return matched;
            }
            [[nodiscard]] std::size_t Count() const
            {
                std::size_t result = 0;
                Each([&](EntityId) { ++result; });
                return result;
            }
            [[nodiscard]] std::vector<EntityId> ToVector() const
            {
                std::vector<EntityId> result;
                Each([&](EntityId id) { result.push_back(id); });
                return result;
            }
            [[nodiscard]] bool Empty() const { return Count() == 0; }

        private:
            World* m_world;
            std::vector<std::type_index> m_required;
            std::vector<std::type_index> m_excluded;
            std::vector<std::function<bool(EntityId)>> m_predicates;

            static void AddType(std::vector<std::type_index>& types, std::type_index type)
            {
                if (std::find(types.begin(), types.end(), type) == types.end())
                    types.push_back(type);
            }
            [[nodiscard]] bool HasContradiction() const
            {
                for (const auto type : m_required)
                    if (std::find(m_excluded.begin(), m_excluded.end(), type) != m_excluded.end())
                        return true;
                return false;
            }
            [[nodiscard]] bool MatchesSignature(const std::vector<std::type_index>& signature) const
            {
                for (const auto type : m_required)
                    if (!std::binary_search(signature.begin(), signature.end(), type)) return false;
                for (const auto type : m_excluded)
                    if (std::binary_search(signature.begin(), signature.end(), type)) return false;
                return true;
            }
        };

        [[nodiscard]] EntityQuery Query() { return EntityQuery(*this); }

        World();
        World(const World&) = delete;
        World& operator=(const World&) = delete;
        World(World&& other);
        World& operator=(World&& other);

        void SetEventBus(Events::EventBus* events) noexcept { m_events = events; }
        [[nodiscard]] Events::EventBus* GetEventBus() const noexcept { return m_events; }
        template<class Event> void PublishEvent(const Event& event) const { if (m_events) m_events->Publish(event); }
        [[nodiscard]] EntityId CreateEntity(std::string name = "Entity", EntityId requestedId = 0);
        [[nodiscard]] bool DestroyEntity(EntityId id);
        // Handle overloads reject stale generations and handles from other worlds.
        [[nodiscard]] bool DestroyEntity(EntityHandle handle);
        [[nodiscard]] Entity* FindEntity(EntityId id) noexcept;
        [[nodiscard]] Entity* FindEntity(EntityHandle handle) noexcept;
        [[nodiscard]] const Entity* FindEntity(EntityHandle handle) const noexcept;
        [[nodiscard]] EntityHandle GetHandle(EntityId id) const noexcept;
        [[nodiscard]] bool IsAlive(EntityHandle handle) const noexcept;
        // parentId == 0 detaches the child and makes it a root entity.
        [[nodiscard]] bool SetParent(EntityId childId, EntityId parentId);
        // An empty parent handle detaches the child; non-empty handles are validated.
        [[nodiscard]] bool SetParent(EntityHandle child, EntityHandle parent = {});
        [[nodiscard]] EntityId GetParent(EntityId childId) const noexcept;
        [[nodiscard]] const std::vector<EntityId>& GetChildren(EntityId parentId) const noexcept;
        // Returns the child's zero-based position among its parent's children.
        // Root entities have no ordered parent list and return npos.
        [[nodiscard]] std::size_t GetSiblingIndex(EntityId childId) const noexcept;
        // Reorders an existing child without changing its parent or local transform.
        // index is interpreted in the final sibling list; roots cannot be reordered here.
        [[nodiscard]] bool SetSiblingIndex(EntityId childId, std::size_t index);
        [[nodiscard]] const Entity* FindEntity(EntityId id) const noexcept;
        [[nodiscard]] const std::vector<Entity>& GetEntities() const noexcept { return m_entities; }
        [[nodiscard]] std::size_t EntityCount() const noexcept { return m_entities.size(); }
        [[nodiscard]] std::uint64_t GetWorldId() const noexcept { return m_worldId; }

        // Bounded replay window. Readers outside this window must resnapshot.
        static constexpr std::size_t MaxChangeJournalRecords = 4096;
        [[nodiscard]] std::uint64_t GetChangeCursor() const noexcept { return m_nextChangeSequence - 1; }
        [[nodiscard]] std::size_t GetRetainedChangeCount() const noexcept { return m_changeJournal.size(); }
        [[nodiscard]] std::uint64_t GetDroppedChangeCount() const noexcept { return m_droppedChangeRecords; }
        [[nodiscard]] std::uint64_t GetOldestChangeCursor() const noexcept
        {
            return m_changeJournal.empty() ? m_nextChangeSequence : m_changeJournal.front().sequence;
        }
        [[nodiscard]] WorldChangeBatch ReadChangesSince(std::uint64_t cursor,
            std::size_t maxRecords = std::numeric_limits<std::size_t>::max()) const
        {
            WorldChangeBatch batch;
            batch.nextCursor = cursor;
            const std::uint64_t oldest = m_changeJournal.empty() ? m_nextChangeSequence
                : m_changeJournal.front().sequence;
            if (cursor >= m_nextChangeSequence ||
                (cursor < std::numeric_limits<std::uint64_t>::max() && cursor + 1 < oldest))
            {
                batch.complete = false;
                return batch;
            }
            const auto first = std::upper_bound(m_changeJournal.begin(), m_changeJournal.end(), cursor,
                [](std::uint64_t sequence, const WorldChangeRecord& record) {
                    return sequence < record.sequence;
                });
            for (auto it = first; it != m_changeJournal.end() && batch.changes.size() < maxRecords; ++it)
            {
                batch.changes.push_back(*it);
                batch.nextCursor = it->sequence;
            }
            return batch;
        }
        [[nodiscard]] bool AcknowledgeChangesThrough(std::uint64_t cursor)
        {
            if (cursor >= m_nextChangeSequence) return false;
            while (!m_changeJournal.empty() && m_changeJournal.front().sequence <= cursor)
                m_changeJournal.pop_front();
            return true;
        }
        template<class T> void MarkComponentChanged(EntityId id)
        {
            if (!HasComponent<T>(id)) return;
            RecordChange(id, WorldChangeKind::ComponentUpdated, std::type_index(typeid(T)));
            if (m_events)
            {
                m_events->Publish(ComponentLifecycleEvent{id, GetHandle(id),
                    std::type_index(typeid(T)), ComponentLifecycleAction::Updated});
                m_events->Publish(ComponentChangedEvent{id, std::type_index(typeid(T)), true});
            }
        }

        // Copies every registered component for one entity. Returns false if a
        // component type is not copy-constructible or either entity is invalid.
        [[nodiscard]] bool CopyEntityComponentsTo(EntityId sourceId, World& destination, EntityId destinationId) const;
        // Replaces all components on an existing entity without changing its
        // entity ID or generation; component lifecycle events are published.
        [[nodiscard]] bool ReplaceEntityComponentsFrom(EntityId destinationId, const World& source, EntityId sourceId);
        void ReserveEntities(std::size_t count) { m_entities.reserve(count); m_entityIndices.reserve(count); }
        // Archetypes group entities by their exact registered component signature.
        [[nodiscard]] std::size_t ArchetypeCount() const noexcept { return m_archetypes.size(); }
        // Introspection used by versioned world serializers to reject unregistered
        // component types instead of silently dropping persistent data.
        [[nodiscard]] std::vector<std::type_index> RegisteredComponentTypes() const
        {
            std::vector<std::type_index> result;
            result.reserve(m_pools.size());
            for (const auto& [type, pool] : m_pools)
                if (pool) result.push_back(type);
            return result;
        }
        [[nodiscard]] bool HasComponentType(EntityId id, std::type_index type) const noexcept
        {
            const auto found = m_pools.find(type);
            return FindEntity(id) && found != m_pools.end() && found->second && found->second->Contains(id);
        }
        // Sparse-set diagnostics and reservation are exposed per component type.
        template<class T> [[nodiscard]] std::size_t ComponentCount() const noexcept
        {
            const auto* pool = FindPool<T>();
            return pool ? pool->Size() : 0;
        }
        template<class T> void ReserveComponents(std::size_t count)
        {
            GetPool<T>().Reserve(count);
        }
        [[nodiscard]] std::size_t ArchetypeEntityCount(const EntityId id) const noexcept
        {
            const auto location = m_entityArchetypes.find(id);
            if (location == m_entityArchetypes.end()) return 0;
            const auto archetype = m_archetypes.find(location->second);
            return archetype == m_archetypes.end() ? 0 : archetype->second.size();
        }

        // Iterate a stable snapshot. New entities are deferred until the next pass;
        // destroyed entities and entities missing required components are skipped.
        // Do not use a component reference after removing it or destroying its entity.
        template<class First, class... Rest, class Function>
        void ForEach(Function&& function)
        {
            const std::type_index firstType(typeid(First));
            std::vector<EntityId> candidates;
            for (const auto& [signature, entityIds] : m_archetypes)
            {
                if (!std::binary_search(signature.begin(), signature.end(), firstType)) continue;
                if (!(std::binary_search(signature.begin(), signature.end(),
                    std::type_index(typeid(Rest))) && ...)) continue;
                candidates.insert(candidates.end(), entityIds.begin(), entityIds.end());
            }

            for (const EntityId id : candidates)
            {
                if (!FindEntity(id) || !HasComponent<First>(id)
                    || !(HasComponent<Rest>(id) && ...)) continue;

                auto* first = GetComponent<First>(id);
                if (!first) continue;
                if constexpr (sizeof...(Rest) == 0)
                    function(id, *first);
                else
                    function(id, *first, *GetComponent<Rest>(id)...);
            }
        }
        void NotifyEntityChanged(EntityId id) const
        {
            if (!FindEntity(id)) return;
            RecordChange(id, WorldChangeKind::EntityUpdated);
            if (m_events) m_events->Publish(EntityUpdatedEvent{id});
        }
        template<class T> void NotifyComponentChanged(EntityId id) const
        {
            if (!GetComponent<T>(id)) return;
            RecordChange(id, WorldChangeKind::ComponentUpdated, std::type_index(typeid(T)));
            if (m_events)
            {
                m_events->Publish(ComponentLifecycleEvent{id, GetHandle(id),
                    std::type_index(typeid(T)), ComponentLifecycleAction::Updated});
                m_events->Publish(ComponentChangedEvent{id, std::type_index(typeid(T)), true});
            }
        }

        template<class T, class... Args>
        T& AddComponent(EntityHandle handle, Args&&... args)
        {
            if (!IsAlive(handle)) throw std::invalid_argument("Entity handle is stale or belongs to another world");
            return AddComponent<T>(handle.id, std::forward<Args>(args)...);
        }

        template<class T, class... Args>
        T& AddComponent(EntityId id, Args&&... args)
        {
            if (!FindEntity(id)) throw std::invalid_argument("Entity does not exist");
            auto& pool = GetPool<T>();
            const bool existed = pool.Contains(id);
            auto& component = pool.InsertOrAssign(id, std::forward<Args>(args)...);
            RefreshArchetype(id);
            RecordChange(id, existed ? WorldChangeKind::ComponentUpdated : WorldChangeKind::ComponentCreated,
                std::type_index(typeid(T)));
            if (m_events)
                m_events->Publish(ComponentLifecycleEvent{id, GetHandle(id),
                    std::type_index(typeid(T)), existed ? ComponentLifecycleAction::Updated : ComponentLifecycleAction::Created});
            if constexpr (std::is_same_v<T, ActorKindComponent>)
            {
                const ActorKind assignedKind = component.kind;
                if (m_events)
                {
                    m_events->Publish(ComponentChangedEvent{id, std::type_index(typeid(T)), true});
                    const auto* current = GetComponent<ActorKindComponent>(id);
                    if (current && current->kind == assignedKind)
                        m_events->Publish(ActorClassifiedEvent{id, assignedKind});
                }
            }
            else if (m_events)
                m_events->Publish(ComponentChangedEvent{id, std::type_index(typeid(T)), true});
            return component;
        }

        template<class T> T* GetComponent(EntityId id) noexcept
        {
            auto* pool = FindPool<T>();
            if (!pool) return nullptr;
            return pool->Find(id);
        }

        template<class T> [[nodiscard]] bool HasComponent(EntityId id) const noexcept
        {
            const auto* pool = FindPool<T>();
            return pool && pool->Contains(id);
        }

        template<class T> [[nodiscard]] bool HasComponent(EntityHandle handle) const noexcept
        {
            return IsAlive(handle) && HasComponent<T>(handle.id);
        }

        // Mutate an existing component through a managed path and publish an
        // Updated lifecycle event only after the callback completes successfully.
        template<class T, class Function>
        [[nodiscard]] bool UpdateComponent(EntityHandle handle, Function&& update)
        {
            return IsAlive(handle) && UpdateComponent<T>(handle.id, std::forward<Function>(update));
        }

        template<class T, class Function>
        [[nodiscard]] bool UpdateComponent(EntityId id, Function&& update)
        {
            T* component = GetComponent<T>(id);
            if (!component || !FindEntity(id)) return false;
            std::invoke(std::forward<Function>(update), *component);
            RecordChange(id, WorldChangeKind::ComponentUpdated, std::type_index(typeid(T)));
            if (m_events)
                m_events->Publish(ComponentLifecycleEvent{id, GetHandle(id),
                    std::type_index(typeid(T)), ComponentLifecycleAction::Updated});
            return true;
        }

        template<class T> T* GetComponent(EntityHandle handle) noexcept
        {
            return IsAlive(handle) ? GetComponent<T>(handle.id) : nullptr;
        }

        template<class T> const T* GetComponent(EntityHandle handle) const noexcept
        {
            return IsAlive(handle) ? GetComponent<T>(handle.id) : nullptr;
        }

        template<class T> const T* GetComponent(EntityId id) const noexcept
        {
            const auto* pool = FindPool<T>();
            if (!pool) return nullptr;
            return pool->Find(id);
        }

        template<class T> bool RemoveComponent(EntityHandle handle)
        {
            return IsAlive(handle) && RemoveComponent<T>(handle.id);
        }

        template<class T> bool RemoveComponent(EntityId id)
        {
            auto* pool = FindPool<T>();
            if (!pool) return false;
            ActorKind removedActorKind = ActorKind::Character;
            bool removedActorClassification = false;
            if constexpr (std::is_same_v<T, ActorKindComponent>)
            {
                const auto* found = pool->Find(id);
                if (found)
                {
                    removedActorKind = found->kind;
                    removedActorClassification = true;
                }
            }
            if (!pool->Contains(id)) return false;
            const EntityHandle removedHandle = GetHandle(id);
            pool->Erase(id);
            RefreshArchetype(id);
            RecordChange(id, WorldChangeKind::ComponentDestroyed, std::type_index(typeid(T)), removedHandle);
            if (m_events)
            {
                m_events->Publish(ComponentLifecycleEvent{id, removedHandle,
                    std::type_index(typeid(T)), ComponentLifecycleAction::Destroyed});
                m_events->Publish(ComponentChangedEvent{id, std::type_index(typeid(T)), false});
                if constexpr (std::is_same_v<T, ActorKindComponent>)
                    if (removedActorClassification && FindEntity(id) && !GetComponent<ActorKindComponent>(id))
                        m_events->Publish(ActorUnclassifiedEvent{id, removedActorKind});
            }
            return true;
        }

    private:
        std::vector<Entity> m_entities;
        std::unordered_map<EntityId, std::size_t> m_entityIndices;
        // Generations survive destruction so a later reuse of a serialized ID cannot
        // make an old runtime handle valid again.
        std::unordered_map<EntityId, std::uint32_t> m_generations;
        std::unordered_map<EntityId, EntityId> m_parents;
        std::unordered_map<EntityId, std::vector<EntityId>> m_children;
        std::uint64_t m_worldId;
        EntityId m_nextId = 1;
        std::unordered_map<std::type_index, std::shared_ptr<PoolBase>> m_pools;
        // Exact component signatures are archetype keys; each entity has one
        // archetype membership and migrates when its signature changes.
        using ArchetypeSignature = std::vector<std::type_index>;
        std::map<ArchetypeSignature, std::vector<EntityId>> m_archetypes;
        std::unordered_map<EntityId, ArchetypeSignature> m_entityArchetypes;
        Events::EventBus* m_events = nullptr;
        mutable std::deque<WorldChangeRecord> m_changeJournal;
        mutable std::uint64_t m_nextChangeSequence = 1;
        mutable std::uint64_t m_droppedChangeRecords = 0;

        void RecordChange(EntityId id, WorldChangeKind kind,
            std::type_index component = std::type_index(typeid(void)), EntityHandle handle = {}) const
        {
            if (m_nextChangeSequence == std::numeric_limits<std::uint64_t>::max())
                throw std::overflow_error("World change sequence space exhausted");
            if (!handle) handle = GetHandle(id);
            m_changeJournal.push_back(WorldChangeRecord{m_nextChangeSequence++, handle, kind, component});
            if (m_changeJournal.size() > MaxChangeJournalRecords)
            {
                m_changeJournal.pop_front();
                if (m_droppedChangeRecords != (std::numeric_limits<std::uint64_t>::max)())
                    ++m_droppedChangeRecords;
            }
        }

        void RefreshArchetype(EntityId id)
        {
            if (!FindEntity(id)) return;
            ArchetypeSignature signature;
            signature.reserve(m_pools.size());
            for (const auto& [type, pool] : m_pools)
                if (pool && pool->Contains(id)) signature.push_back(type);
            std::sort(signature.begin(), signature.end());
            const auto current = m_entityArchetypes.find(id);
            if (current != m_entityArchetypes.end() && current->second == signature) return;
            if (current != m_entityArchetypes.end())
            {
                auto oldArchetype = m_archetypes.find(current->second);
                if (oldArchetype != m_archetypes.end())
                {
                    auto& ids = oldArchetype->second;
                    ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
                    if (ids.empty()) m_archetypes.erase(oldArchetype);
                }
                m_entityArchetypes.erase(current);
            }
            m_archetypes[signature].push_back(id);
            m_entityArchetypes.emplace(id, std::move(signature));
        }

        void RemoveFromArchetype(EntityId id) noexcept
        {
            const auto current = m_entityArchetypes.find(id);
            if (current == m_entityArchetypes.end()) return;
            auto archetype = m_archetypes.find(current->second);
            if (archetype != m_archetypes.end())
            {
                auto& ids = archetype->second;
                ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
                if (ids.empty()) m_archetypes.erase(archetype);
            }
            m_entityArchetypes.erase(current);
        }

        template<class T> ComponentPool<T>& GetPool()
        {
            const std::type_index key(typeid(T));
            auto it = m_pools.find(key);
            if (it == m_pools.end())
                it = m_pools.emplace(key, std::make_shared<ComponentPool<T>>()).first;
            return *static_cast<ComponentPool<T>*>(it->second.get());
        }

        template<class T> ComponentPool<T>* FindPool() noexcept
        {
            const auto it = m_pools.find(std::type_index(typeid(T)));
            return it == m_pools.end() ? nullptr : static_cast<ComponentPool<T>*>(it->second.get());
        }

        template<class T> const ComponentPool<T>* FindPool() const noexcept
        {
            const auto it = m_pools.find(std::type_index(typeid(T)));
            return it == m_pools.end() ? nullptr : static_cast<const ComponentPool<T>*>(it->second.get());
        }
    };
}
