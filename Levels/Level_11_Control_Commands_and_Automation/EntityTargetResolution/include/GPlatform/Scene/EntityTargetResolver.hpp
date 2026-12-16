#pragma once

#include "GPlatform/Scene/World.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    enum class EntityTargetStatus
    {
        Resolved,
        NotSpecified,
        NotFound,
        Ambiguous,
        StaleHandle,
        InvalidRequest
    };

    struct EntityTargetQuery
    {
        std::optional<EntityId> id;
        std::string exactName;
        EntityHandle handle{};
        EntityHandle selection{};
        bool useSelection = false;
    };

    struct EntityTargetResult
    {
        EntityTargetStatus status = EntityTargetStatus::NotSpecified;
        EntityId entity = 0;
        EntityHandle handle{};
        std::vector<EntityId> candidates;

        [[nodiscard]] bool Succeeded() const noexcept
        {
            return status == EntityTargetStatus::Resolved && entity != 0 && static_cast<bool>(handle);
        }
    };

    // Resolves one unambiguous, live entity. Explicit selectors never silently
    // fall back to the current selection when they fail.
    class EntityTargetResolver final
    {
    public:
        [[nodiscard]] static EntityTargetResult Resolve(
            const World& world, const EntityTargetQuery& query)
        {
            const int selectors = static_cast<int>(query.id.has_value())
                + static_cast<int>(!query.exactName.empty())
                + static_cast<int>(static_cast<bool>(query.handle))
                + static_cast<int>(query.useSelection);
            if (selectors == 0) return {};
            if (selectors != 1)
                return {EntityTargetStatus::InvalidRequest};

            if (query.handle)
                return ResolveHandle(world, query.handle);
            if (query.id)
                return ResolveId(world, *query.id);
            if (query.useSelection)
            {
                if (!query.selection)
                    return {EntityTargetStatus::NotSpecified};
                return ResolveHandle(world, query.selection);
            }
            return ResolveName(world, query.exactName);
        }

        [[nodiscard]] static EntityTargetResult ResolveId(
            const World& world, EntityId id)
        {
            if (id == 0) return {EntityTargetStatus::InvalidRequest};
            const Entity* entity = world.FindEntity(id);
            if (!entity) return {EntityTargetStatus::NotFound};
            const EntityHandle handle = world.GetHandle(id);
            if (!world.IsAlive(handle))
                return {EntityTargetStatus::StaleHandle};
            EntityTargetResult result;
            result.status = EntityTargetStatus::Resolved;
            result.entity = entity->id;
            result.handle = handle;
            result.candidates.push_back(entity->id);
            return result;
        }

        [[nodiscard]] static EntityTargetResult ResolveName(
            const World& world, const std::string& exactName)
        {
            if (exactName.empty())
                return {EntityTargetStatus::InvalidRequest};

            EntityTargetResult result;
            for (const Entity& entity : world.GetEntities())
            {
                if (FoldAscii(entity.name) == FoldAscii(exactName))
                    result.candidates.push_back(entity.id);
            }

            if (result.candidates.empty())
            {
                result.status = EntityTargetStatus::NotFound;
                return result;
            }
            if (result.candidates.size() != 1)
            {
                result.status = EntityTargetStatus::Ambiguous;
                return result;
            }
            return ResolveId(world, result.candidates.front());
        }

    private:
        [[nodiscard]] static std::string FoldAscii(std::string value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](unsigned char c) {
                    return c >= 'A' && c <= 'Z'
                        ? static_cast<char>(c - 'A' + 'a')
                        : static_cast<char>(c);
                });
            return value;
        }

        [[nodiscard]] static EntityTargetResult ResolveHandle(
            const World& world, EntityHandle handle)
        {
            if (!handle)
                return {EntityTargetStatus::InvalidRequest};
            if (!world.IsAlive(handle))
                return {EntityTargetStatus::StaleHandle};
            const Entity* entity = world.FindEntity(handle);
            if (!entity)
                return {EntityTargetStatus::StaleHandle};
            EntityTargetResult result;
            result.status = EntityTargetStatus::Resolved;
            result.entity = entity->id;
            result.handle = handle;
            result.candidates.push_back(entity->id);
            return result;
        }
    };
}
