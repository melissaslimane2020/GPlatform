#pragma once

#include "GPlatform/Scene/World.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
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
        InvalidRequest,
        InvalidScope,
        ResourceLimitExceeded
    };

    enum class EntityTargetSource
    {
        None,
        WorldEntityId,
        SafeHandle,
        ExactName,
        CurrentSelection
    };

    struct EntityTargetQuery
    {
        // EntityId is scoped to the World passed to Resolve. Use handle when a
        // caller must prove a particular entity generation and World lifetime.
        std::optional<EntityId> id;
        std::string exactName;
        EntityHandle handle{};
        EntityHandle selection{};
        bool useSelection = false;

        // Optional explicit scope assertion. The World argument is always the
        // actual search scope; this field prevents accidentally reusing a query
        // prepared for a different World.
        std::optional<std::uint64_t> expectedWorldId;
    };

    struct EntityTargetResult
    {
        EntityTargetStatus status = EntityTargetStatus::NotSpecified;
        EntityTargetSource source = EntityTargetSource::None;
        EntityId entity = 0;
        EntityHandle handle{};
        std::uint64_t scopeWorldId = 0;
        std::vector<EntityId> candidates;
        // Candidate handles are display/inspection references only. Consumers
        // must revalidate one after explicit user choice before execution.
        std::vector<EntityHandle> candidateHandles;

        [[nodiscard]] bool Succeeded() const noexcept
        {
            return status == EntityTargetStatus::Resolved && entity != 0
                && static_cast<bool>(handle) && scopeWorldId == handle.world;
        }
    };

    // Resolves one unambiguous, live entity inside the explicitly supplied
    // World. This is a read-only query: it never mutates the World or grants
    // access. Approximate matching and implicit cross-World lookup are absent.
    class EntityTargetResolver final
    {
    public:
        static constexpr std::size_t MaxExactNameBytes = 256;
        static constexpr std::size_t MaxCandidates = 256;

        [[nodiscard]] static EntityTargetResult Resolve(
            const World& world, const EntityTargetQuery& query)
        {
            const bool hasHandleFields = HasAnyHandleField(query.handle);
            const bool hasSelectionFields = HasAnyHandleField(query.selection);
            const int selectors = static_cast<int>(query.id.has_value())
                + static_cast<int>(!query.exactName.empty())
                + static_cast<int>(hasHandleFields)
                + static_cast<int>(query.useSelection || hasSelectionFields);

            if (query.expectedWorldId
                && (*query.expectedWorldId == 0 || *query.expectedWorldId != world.GetWorldId()))
                return Failure(EntityTargetStatus::InvalidScope, world);

            if (selectors == 0)
                return Failure(EntityTargetStatus::NotSpecified, world);
            if (selectors != 1)
                return Failure(EntityTargetStatus::InvalidRequest, world);
            if (query.id && *query.id == 0)
                return Failure(EntityTargetStatus::InvalidRequest, world);
            if (hasHandleFields && !static_cast<bool>(query.handle))
                return Failure(EntityTargetStatus::InvalidRequest, world);
            if (hasSelectionFields && !static_cast<bool>(query.selection))
                return Failure(EntityTargetStatus::InvalidRequest, world,
                    EntityTargetSource::CurrentSelection);
            if (hasSelectionFields && !query.useSelection)
                return Failure(EntityTargetStatus::InvalidRequest, world,
                    EntityTargetSource::CurrentSelection);

            if (query.handle)
                return ResolveHandle(world, query.handle, EntityTargetSource::SafeHandle);
            if (query.id)
                return ResolveId(world, *query.id);
            if (query.useSelection)
            {
                if (!query.selection)
                    return Failure(EntityTargetStatus::NotSpecified, world,
                        EntityTargetSource::CurrentSelection);
                return ResolveHandle(world, query.selection, EntityTargetSource::CurrentSelection);
            }
            return ResolveName(world, query.exactName);
        }

        [[nodiscard]] static EntityTargetResult ResolveId(
            const World& world, EntityId id)
        {
            if (id == 0)
                return Failure(EntityTargetStatus::InvalidRequest, world, EntityTargetSource::WorldEntityId);
            const Entity* entity = world.FindEntity(id);
            if (!entity)
                return Failure(EntityTargetStatus::NotFound, world, EntityTargetSource::WorldEntityId);
            const EntityHandle handle = world.GetHandle(id);
            if (!world.IsAlive(handle))
                return Failure(EntityTargetStatus::StaleHandle, world, EntityTargetSource::WorldEntityId);
            return Resolved(world, *entity, handle, EntityTargetSource::WorldEntityId);
        }

        [[nodiscard]] static EntityTargetResult ResolveName(
            const World& world, const std::string& exactName)
        {
            std::string normalized;
            if (!NormalizeExactName(exactName, normalized))
                return Failure(EntityTargetStatus::InvalidRequest, world, EntityTargetSource::ExactName);

            EntityTargetResult result;
            result.scopeWorldId = world.GetWorldId();
            result.source = EntityTargetSource::ExactName;

            for (const Entity& entity : world.GetEntities())
            {
                std::string candidate;
                if (!NormalizeExactName(entity.name, candidate) || candidate != normalized)
                    continue;

                if (result.candidates.size() == MaxCandidates)
                    return Failure(EntityTargetStatus::ResourceLimitExceeded, world,
                        EntityTargetSource::ExactName);

                result.candidates.push_back(entity.id);
                result.candidateHandles.push_back(world.GetHandle(entity.id));
            }

            if (result.candidates.empty())
            {
                result.status = EntityTargetStatus::NotFound;
                return result;
            }
            if (result.candidates.size() != 1)
            {
                result.status = EntityTargetStatus::Ambiguous;
                // Stable ordering is for presentation only, never a tie-breaker.
                std::vector<std::size_t> order(result.candidates.size());
                for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
                std::sort(order.begin(), order.end(), [&result](std::size_t a, std::size_t b) {
                    return result.candidates[a] < result.candidates[b];
                });
                std::vector<EntityId> sortedIds;
                std::vector<EntityHandle> sortedHandles;
                sortedIds.reserve(order.size());
                sortedHandles.reserve(order.size());
                for (const auto index : order)
                {
                    sortedIds.push_back(result.candidates[index]);
                    sortedHandles.push_back(result.candidateHandles[index]);
                }
                result.candidates = std::move(sortedIds);
                result.candidateHandles = std::move(sortedHandles);
                return result;
            }

            const EntityHandle handle = result.candidateHandles.front();
            if (!world.IsAlive(handle))
                return Failure(EntityTargetStatus::StaleHandle, world,
                    EntityTargetSource::ExactName);
            const Entity* entity = world.FindEntity(handle);
            if (!entity)
                return Failure(EntityTargetStatus::StaleHandle, world,
                    EntityTargetSource::ExactName);
            return Resolved(world, *entity, handle, EntityTargetSource::ExactName);
        }

    private:
        [[nodiscard]] static bool HasAnyHandleField(const EntityHandle& handle) noexcept
        {
            return handle.id != 0 || handle.generation != 0 || handle.world != 0;
        }

        // Version 1 comparison policy: trim ASCII edge whitespace and fold
        // ASCII A-Z only. Non-ASCII UTF-8 bytes remain exact; no locale-dependent
        // or lossy Unicode transformation is performed.
        [[nodiscard]] static bool NormalizeExactName(
            const std::string& value, std::string& normalized)
        {
            if (value.empty() || value.size() > MaxExactNameBytes)
                return false;
            std::size_t first = 0;
            std::size_t last = value.size();
            while (first < last && IsAsciiWhitespace(static_cast<unsigned char>(value[first])))
                ++first;
            while (last > first && IsAsciiWhitespace(static_cast<unsigned char>(value[last - 1])))
                --last;
            if (first == last)
                return false;

            normalized.assign(value.begin() + static_cast<std::ptrdiff_t>(first),
                value.begin() + static_cast<std::ptrdiff_t>(last));
            for (char& c : normalized)
            {
                const auto byte = static_cast<unsigned char>(c);
                if (byte == 0 || (byte < 0x20 && !IsAsciiWhitespace(byte)))
                    return false;
                if (byte >= 'A' && byte <= 'Z')
                    c = static_cast<char>(byte - 'A' + 'a');
            }
            return true;
        }

        [[nodiscard]] static bool IsAsciiWhitespace(unsigned char value) noexcept
        {
            return value == ' ' || value == '\t' || value == '\n'
                || value == '\r' || value == '\f' || value == '\v';
        }

        [[nodiscard]] static EntityTargetResult Failure(
            EntityTargetStatus status, const World& world,
            EntityTargetSource source = EntityTargetSource::None)
        {
            EntityTargetResult result;
            result.status = status;
            result.source = source;
            result.scopeWorldId = world.GetWorldId();
            return result;
        }

        [[nodiscard]] static EntityTargetResult Resolved(
            const World& world, const Entity& entity, EntityHandle handle,
            EntityTargetSource source)
        {
            EntityTargetResult result;
            result.status = EntityTargetStatus::Resolved;
            result.source = source;
            result.entity = entity.id;
            result.handle = handle;
            result.scopeWorldId = world.GetWorldId();
            result.candidates.push_back(entity.id);
            result.candidateHandles.push_back(handle);
            return result;
        }

        [[nodiscard]] static EntityTargetResult ResolveHandle(
            const World& world, EntityHandle handle, EntityTargetSource source)
        {
            if (!handle)
                return Failure(EntityTargetStatus::InvalidRequest, world, source);
            if (!world.IsAlive(handle))
                return Failure(EntityTargetStatus::StaleHandle, world, source);
            const Entity* entity = world.FindEntity(handle);
            if (!entity)
                return Failure(EntityTargetStatus::StaleHandle, world, source);
            return Resolved(world, *entity, handle, source);
        }
    };
}
