#include "GPlatform/Scene/World.hpp"
#include <algorithm>
#include <limits>
#include <cmath>

namespace
{
    std::atomic<std::uint64_t> g_nextWorldId{1};

    using Matrix4 = std::array<float, 16>;

    Matrix4 Multiply(const Matrix4& a, const Matrix4& b) noexcept
    {
        Matrix4 result{};
        for (std::size_t row = 0; row < 4; ++row)
            for (std::size_t column = 0; column < 4; ++column)
                for (std::size_t k = 0; k < 4; ++k)
                    result[row * 4 + column] += a[row * 4 + k] * b[k * 4 + column];
        return result;
    }

    Matrix4 MakeLocalMatrix(const GPlatform::Scene::TransformComponent& transform) noexcept
    {
        const float sx = std::sin(transform.rotation[0]);
        const float cx = std::cos(transform.rotation[0]);
        const float sy = std::sin(transform.rotation[1]);
        const float cy = std::cos(transform.rotation[1]);
        const float sz = std::sin(transform.rotation[2]);
        const float cz = std::cos(transform.rotation[2]);
        const float scaleX = transform.scale[0];
        const float scaleY = transform.scale[1];
        const float scaleZ = transform.scale[2];

        return Matrix4{
            cz * cy * scaleX, (cz * sy * sx - sz * cx) * scaleY, (cz * sy * cx + sz * sx) * scaleZ, transform.position[0],
            sz * cy * scaleX, (sz * sy * sx + cz * cx) * scaleY, (sz * sy * cx - cz * sx) * scaleZ, transform.position[1],
            -sy * scaleX,      cy * sx * scaleY,                  cy * cx * scaleZ,                  transform.position[2],
            0.0f, 0.0f, 0.0f, 1.0f
        };
    }

    std::uint64_t AllocateWorldId()
    {
        auto current = g_nextWorldId.load(std::memory_order_relaxed);
        for (;;)
        {
            if (current == std::numeric_limits<std::uint64_t>::max())
                throw std::overflow_error("World identifier space exhausted");
            if (g_nextWorldId.compare_exchange_weak(current, current + 1,
                std::memory_order_relaxed, std::memory_order_relaxed))
                return current;
        }
    }
}

namespace GPlatform::Scene
{
    World::World() : m_worldId(AllocateWorldId()) {}

    World::World(World&& other)
        : m_entities(std::move(other.m_entities)),
          m_entityIndices(std::move(other.m_entityIndices)),
          m_generations(std::move(other.m_generations)),
          m_parents(std::move(other.m_parents)),
          m_children(std::move(other.m_children)),
          m_worldId(other.m_worldId),
          m_nextId(other.m_nextId),
          m_pools(std::move(other.m_pools)),
          m_archetypes(std::move(other.m_archetypes)),
          m_entityArchetypes(std::move(other.m_entityArchetypes)),
          m_events(other.m_events),
          m_changeJournal(std::move(other.m_changeJournal)),
          m_nextChangeSequence(other.m_nextChangeSequence)
    {
        other.m_worldId = AllocateWorldId();
        other.m_nextId = 1;
        other.m_events = nullptr;
        other.m_entities.clear();
        other.m_entityIndices.clear();
        other.m_generations.clear();
        other.m_parents.clear();
        other.m_children.clear();
        other.m_pools.clear();
        other.m_archetypes.clear();
        other.m_entityArchetypes.clear();
        other.m_changeJournal.clear();
        other.m_nextChangeSequence = 1;
    }

    World& World::operator=(World&& other)
    {
        if (this == &other) return *this;
        const auto replacementWorldId = AllocateWorldId();
        m_entities = std::move(other.m_entities);
        m_entityIndices = std::move(other.m_entityIndices);
        m_generations = std::move(other.m_generations);
        m_parents = std::move(other.m_parents);
        m_children = std::move(other.m_children);
        m_worldId = other.m_worldId;
        m_nextId = other.m_nextId;
        m_pools = std::move(other.m_pools);
        m_archetypes = std::move(other.m_archetypes);
        m_entityArchetypes = std::move(other.m_entityArchetypes);
        m_events = other.m_events;
        m_changeJournal = std::move(other.m_changeJournal);
        m_nextChangeSequence = other.m_nextChangeSequence;
        other.m_worldId = replacementWorldId;
        other.m_nextId = 1;
        other.m_events = nullptr;
        other.m_entities.clear();
        other.m_entityIndices.clear();
        other.m_generations.clear();
        other.m_pools.clear();
        other.m_archetypes.clear();
        other.m_entityArchetypes.clear();
        other.m_changeJournal.clear();
        other.m_nextChangeSequence = 1;
        return *this;
    }

    bool World::CopyEntityComponentsTo(const EntityId sourceId, World& destination,
        const EntityId destinationId) const
    {
        if (!FindEntity(sourceId) || !destination.FindEntity(destinationId)) return false;
        if (this == &destination && sourceId == destinationId) return true;
        for (const auto& [type, pool] : m_pools)
        {
            (void)type;
            if (pool && !pool->CanCopy(sourceId)) return false;
        }
        for (const auto& [type, pool] : m_pools)
        {
            (void)type;
            if (pool && !pool->CopyTo(sourceId, destination, destinationId)) return false;
        }
        return true;
    }

    bool World::ReplaceEntityComponentsFrom(const EntityId destinationId,
        const World& source, const EntityId sourceId)
    {
        if (!FindEntity(destinationId) || !source.FindEntity(sourceId)) return false;
        if (this == &source) return destinationId == sourceId;
        for (const auto& [type, pool] : source.m_pools)
        {
            (void)type;
            if (pool && !pool->CanCopy(sourceId)) return false;
        }
        const EntityHandle destinationHandle = GetHandle(destinationId);
        std::vector<std::type_index> replacedComponents;
        for (auto& [type, pool] : m_pools)
        {
            if (!pool || !pool->Contains(destinationId)) continue;
            replacedComponents.push_back(type);
            pool->Erase(destinationId);
            RecordChange(destinationId, WorldChangeKind::ComponentDestroyed, type, destinationHandle);
        }
        RefreshArchetype(destinationId);
        if (m_events)
            for (const auto type : replacedComponents)
            {
                m_events->Publish(ComponentLifecycleEvent{destinationId, destinationHandle,
                    type, ComponentLifecycleAction::Destroyed});
                m_events->Publish(ComponentChangedEvent{destinationId, type, false});
            }
        return source.CopyEntityComponentsTo(sourceId, *this, destinationId);
    }

    EntityId World::CreateEntity(std::string name, const EntityId requestedId)
    {
        const EntityId id = requestedId == 0 ? m_nextId : requestedId;
        if (id == 0 || FindEntity(id)) throw std::invalid_argument("Entity identifier is invalid or already in use");
        if (id >= m_nextId)
        {
            if (id == std::numeric_limits<EntityId>::max())
                throw std::overflow_error("Entity identifier space exhausted");
            m_nextId = id + 1;
        }
        auto [generationIt, generationInserted] = m_generations.try_emplace(id, 1);
        (void)generationInserted;
        if (generationIt->second == 0 || generationIt->second == std::numeric_limits<std::uint32_t>::max())
            throw std::overflow_error("Entity generation space exhausted");
        m_entities.push_back({id, std::move(name), true});
        try
        {
            m_entityIndices.emplace(id, m_entities.size() - 1);
            AddComponent<TransformComponent>(id);
        }
        catch (...)
        {
            m_entityIndices.erase(id);
            m_entities.pop_back();
            throw;
        }
        RecordChange(id, WorldChangeKind::EntityCreated);
        if (m_events) m_events->Publish(EntityCreatedEvent{id, m_entities.back().name});
        return id;
    }

    bool World::DestroyEntity(const EntityId id)
    {
        if (!FindEntity(id)) return false;

        // Destroy descendants before their parent so no surviving entity can retain
        // a dangling parent reference.
        std::vector<EntityId> pending{id};
        std::vector<EntityId> removalOrder;
        while (!pending.empty())
        {
            const EntityId current = pending.back();
            pending.pop_back();
            removalOrder.push_back(current);
            const auto children = m_children.find(current);
            if (children != m_children.end())
                pending.insert(pending.end(), children->second.begin(), children->second.end());
        }

        for (auto it = removalOrder.rbegin(); it != removalOrder.rend(); ++it)
        {
            const EntityId current = *it;
            const EntityHandle destroyedHandle = GetHandle(current);
            const auto parent = m_parents.find(current);
            if (parent != m_parents.end())
            {
                auto siblings = m_children.find(parent->second);
                if (siblings != m_children.end())
                {
                    auto& values = siblings->second;
                    values.erase(std::remove(values.begin(), values.end(), current), values.end());
                    if (values.empty()) m_children.erase(siblings);
                }
                m_parents.erase(parent);
            }
            m_children.erase(current);

            RemoveFromArchetype(current);
            const auto index = m_entityIndices.find(current);
            if (index == m_entityIndices.end()) continue;
            const std::size_t removedIndex = index->second;
            const std::size_t lastIndex = m_entities.size() - 1;
            if (removedIndex != lastIndex)
            {
                m_entities[removedIndex] = std::move(m_entities[lastIndex]);
                m_entityIndices[m_entities[removedIndex].id] = removedIndex;
            }
            m_entities.pop_back();
            m_entityIndices.erase(index);
            auto generation = m_generations.find(current);
            if (generation != m_generations.end() && generation->second < std::numeric_limits<std::uint32_t>::max())
                ++generation->second;
            const auto* actor = GetComponent<ActorKindComponent>(current);
            const bool wasActor = actor != nullptr;
            const ActorKind actorKind = wasActor ? actor->kind : ActorKind::Character;
            std::vector<std::type_index> destroyedComponents;
            for (auto& [type, pool] : m_pools)
            {
                if (!pool || !pool->Contains(current)) continue;
                destroyedComponents.push_back(type);
                pool->Erase(current);
            }
            // Publish only after the entity and all its components are fully removed.
            for (const auto type : destroyedComponents)
            {
                RecordChange(current, WorldChangeKind::ComponentDestroyed, type, destroyedHandle);
                if (m_events)
                    m_events->Publish(ComponentLifecycleEvent{current, destroyedHandle,
                        type, ComponentLifecycleAction::Destroyed});
            }
            RecordChange(current, WorldChangeKind::EntityDestroyed, std::type_index(typeid(void)), destroyedHandle);
            if (m_events && wasActor) m_events->Publish(ActorDestroyedEvent{current, actorKind});
            if (m_events) m_events->Publish(EntityDestroyedEvent{current});
        }
        return true;
    }

    bool World::SetParent(const EntityHandle child, const EntityHandle parent)
    {
        if (!IsAlive(child) || (parent && !IsAlive(parent))) return false;
        return SetParent(child.id, parent ? parent.id : 0);
    }

    bool World::SetParent(const EntityId childId, const EntityId parentId)
    {
        if (!FindEntity(childId) || (parentId != 0 && !FindEntity(parentId)) || childId == parentId)
            return false;

        // Walk upwards from the proposed parent; encountering the child would create a cycle.
        EntityId ancestor = parentId;
        std::size_t traversed = 0;
        while (ancestor != 0)
        {
            if (ancestor == childId || ++traversed > m_entities.size()) return false;
            const auto found = m_parents.find(ancestor);
            ancestor = found == m_parents.end() ? 0 : found->second;
        }

        const auto existing = m_parents.find(childId);
        if ((existing == m_parents.end() && parentId == 0) ||
            (existing != m_parents.end() && existing->second == parentId))
            return true;

        const EntityId oldParentId = existing == m_parents.end() ? 0 : existing->second;
        if (parentId != 0)
        {
            auto [newParentChildren, insertedParentEntry] = m_children.try_emplace(parentId);
            (void)insertedParentEntry;
            try
            {
                newParentChildren->second.push_back(childId);
                if (existing == m_parents.end())
                    m_parents.emplace(childId, parentId);
                else
                    existing->second = parentId;
            }
            catch (...)
            {
                auto& values = newParentChildren->second;
                if (!values.empty() && values.back() == childId) values.pop_back();
                if (values.empty()) m_children.erase(newParentChildren);
                throw;
            }
        }
        else
        {
            m_parents.erase(childId);
        }

        if (oldParentId != 0)
        {
            auto oldChildren = m_children.find(oldParentId);
            if (oldChildren != m_children.end())
            {
                auto& values = oldChildren->second;
                values.erase(std::remove(values.begin(), values.end(), childId), values.end());
                if (values.empty()) m_children.erase(oldChildren);
            }
        }
        RecordChange(childId, WorldChangeKind::EntityUpdated);
        if (m_events) m_events->Publish(EntityUpdatedEvent{childId});
        return true;
    }

    EntityId World::GetParent(const EntityId childId) const noexcept
    {
        const auto found = m_parents.find(childId);
        return found == m_parents.end() ? 0 : found->second;
    }

    const std::vector<EntityId>& World::GetChildren(const EntityId parentId) const noexcept
    {
        static const std::vector<EntityId> empty;
        const auto found = m_children.find(parentId);
        return found == m_children.end() ? empty : found->second;
    }

    std::size_t World::GetSiblingIndex(const EntityId childId) const noexcept
    {
        const auto parent = m_parents.find(childId);
        if (parent == m_parents.end()) return std::numeric_limits<std::size_t>::max();
        const auto siblings = m_children.find(parent->second);
        if (siblings == m_children.end()) return std::numeric_limits<std::size_t>::max();
        const auto position = std::find(siblings->second.begin(), siblings->second.end(), childId);
        if (position == siblings->second.end()) return std::numeric_limits<std::size_t>::max();
        return static_cast<std::size_t>(std::distance(siblings->second.begin(), position));
    }

    bool World::SetSiblingIndex(const EntityId childId, const std::size_t index)
    {
        if (!FindEntity(childId)) return false;
        const auto parent = m_parents.find(childId);
        if (parent == m_parents.end()) return false;
        const auto siblings = m_children.find(parent->second);
        if (siblings == m_children.end() || index >= siblings->second.size()) return false;

        auto& ordered = siblings->second;
        const auto position = std::find(ordered.begin(), ordered.end(), childId);
        if (position == ordered.end()) return false;
        const auto currentIndex = static_cast<std::size_t>(std::distance(ordered.begin(), position));
        if (currentIndex == index) return true;

        ordered.erase(position);
        ordered.insert(ordered.begin() + static_cast<std::ptrdiff_t>(index), childId);
        RecordChange(childId, WorldChangeKind::EntityUpdated);
        if (m_events) m_events->Publish(EntityUpdatedEvent{childId});
        return true;
    }

    bool World::GetWorldTransform(const EntityId id, WorldTransform& result) const
    {
        if (!FindEntity(id)) return false;
        std::vector<EntityId> chain;
        EntityId current = id;
        std::size_t traversed = 0;
        while (current != 0)
        {
            if (++traversed > m_entities.size()) return false;
            chain.push_back(current);
            const auto parent = m_parents.find(current);
            current = parent == m_parents.end() ? 0 : parent->second;
            if (current != 0 && !FindEntity(current)) return false;
        }

        Matrix4 world = Matrix4{1.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, 1.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, 1.0f, 0.0f,
                                0.0f, 0.0f, 0.0f, 1.0f};
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            const auto* transform = GetComponent<TransformComponent>(*it);
            if (!transform) return false;
            world = Multiply(world, MakeLocalMatrix(*transform));
        }
        result.matrix = world;
        return true;
    }

    EntityHandle World::GetHandle(const EntityId id) const noexcept
    {
        const auto generation = m_generations.find(id);
        if (generation == m_generations.end() || !FindEntity(id)) return {};
        return EntityHandle{id, generation->second, m_worldId};
    }

    bool World::IsAlive(const EntityHandle handle) const noexcept
    {
        if (!handle || handle.world != m_worldId) return false;
        const auto generation = m_generations.find(handle.id);
        return generation != m_generations.end() && generation->second == handle.generation && FindEntity(handle.id);
    }

    bool World::DestroyEntity(const EntityHandle handle)
    {
        return IsAlive(handle) && DestroyEntity(handle.id);
    }

    Entity* World::FindEntity(const EntityHandle handle) noexcept
    {
        return IsAlive(handle) ? FindEntity(handle.id) : nullptr;
    }

    const Entity* World::FindEntity(const EntityHandle handle) const noexcept
    {
        return IsAlive(handle) ? FindEntity(handle.id) : nullptr;
    }

    Entity* World::FindEntity(const EntityId id) noexcept
    {
        const auto found = m_entityIndices.find(id);
        return found == m_entityIndices.end() ? nullptr : &m_entities[found->second];
    }

    const Entity* World::FindEntity(const EntityId id) const noexcept
    {
        const auto found = m_entityIndices.find(id);
        return found == m_entityIndices.end() ? nullptr : &m_entities[found->second];
    }
}
