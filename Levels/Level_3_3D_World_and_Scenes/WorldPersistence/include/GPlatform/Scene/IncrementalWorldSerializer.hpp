#pragma once

#include "GPlatform/Scene/WorldSerializer.hpp"

#include <algorithm>
#include <cstdint>
#include <istream>
#include <limits>
#include <memory>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    struct IncrementalSerializationStats
    {
        std::uint64_t fromCursor = 0;
        std::uint64_t toCursor = 0;
        std::size_t changedEntities = 0;
        std::size_t deletedEntities = 0;
        std::size_t payloadBytes = 0;
    };

    // Entity-granular write-ahead delta stream. Each changed entity is encoded
    // with the same registered/versioned component codecs as WorldSerializer.
    // Consumers keep their own cursor and advance it only after ApplyDelta succeeds.
    class IncrementalWorldSerializer final
    {
    public:
        static constexpr std::uint32_t FormatVersion = 1;
        static constexpr std::uint32_t MaximumDeltaEntities = 1'000'000;
        static constexpr std::uint64_t MaximumEntityArchiveBytes = 64ull * 1024ull * 1024ull;
        static constexpr std::uint32_t Signature = 0x4C445047; // GPDL

        [[nodiscard]] static bool SaveDelta(const World& world,
            const WorldSerializer& serializer, std::uint64_t cursor,
            std::ostream& output, IncrementalSerializationStats* stats = nullptr,
            std::string* error = nullptr)
        {
            try
            {
                const WorldChangeBatch batch = world.ReadChangesSince(cursor);
                if (!batch.complete)
                    throw std::runtime_error("Incremental cursor is stale or ahead of the world's change journal.");

                std::set<EntityId> changed;
                for (const auto& change : batch.changes)
                    if (change.entity.id != 0) changed.insert(change.entity.id);
                if (changed.size() > MaximumDeltaEntities)
                    throw std::runtime_error("Incremental delta exceeds the entity safety limit.");

                std::ostringstream archive(std::ios::out | std::ios::binary);
                Write(archive, Signature);
                Write(archive, FormatVersion);
                Write(archive, cursor);
                Write(archive, batch.nextCursor);
                Write(archive, static_cast<std::uint32_t>(changed.size()));

                IncrementalSerializationStats result;
                result.fromCursor = cursor;
                result.toCursor = batch.nextCursor;
                result.changedEntities = changed.size();

                for (const EntityId id : changed)
                {
                    const Entity* entity = world.FindEntity(id);
                    Write(archive, id);
                    Write(archive, static_cast<std::uint8_t>(entity ? 0 : 1));
                    if (!entity)
                    {
                        Write(archive, EntityId{0});
                        Write(archive, std::uint64_t{0});
                        ++result.deletedEntities;
                        continue;
                    }

                    World singleEntity;
                    const EntityId copiedId = singleEntity.CreateEntity(entity->name, id);
                    singleEntity.FindEntity(copiedId)->enabled = entity->enabled;
                    if (!world.CopyEntityComponentsTo(id, singleEntity, copiedId))
                        throw std::runtime_error("A changed entity contains a component that cannot be copied for incremental serialization.");

                    std::ostringstream entityArchive(std::ios::out | std::ios::binary);
                    std::string encodeError;
                    if (!serializer.Save(singleEntity, entityArchive, &encodeError))
                        throw std::runtime_error("Could not encode changed entity " + std::to_string(id) + ": " + encodeError);
                    const std::string bytes = entityArchive.str();
                    if (bytes.size() > MaximumEntityArchiveBytes)
                        throw std::runtime_error("Changed entity archive exceeds 64 MiB.");

                    Write(archive, world.GetParent(id));
                    Write(archive, static_cast<std::uint64_t>(bytes.size()));
                    archive.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                    if (!archive) throw std::runtime_error("Failed writing incremental entity archive.");
                    result.payloadBytes += bytes.size();
                }

                const std::string bytes = archive.str();
                output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                if (!output) throw std::runtime_error("Failed writing incremental delta stream.");
                if (stats) *stats = result;
                return true;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return false;
            }
        }

        // The caller-owned cursor is the acknowledgement. It is not advanced on
        // malformed data, missing schemas, parent conflicts, or failed decoding.
        [[nodiscard]] static bool ApplyDelta(World& destination,
            const WorldSerializer& serializer, std::uint64_t& cursor,
            std::istream& input, std::string* error = nullptr)
        {
            struct Record
            {
                EntityId id = 0;
                bool deleted = false;
                EntityId parent = 0;
                std::unique_ptr<World> decoded;
            };

            try
            {
                if (Read<std::uint32_t>(input) != Signature)
                    throw std::runtime_error("Invalid incremental delta signature.");
                if (Read<std::uint32_t>(input) != FormatVersion)
                    throw std::runtime_error("Unsupported incremental delta format version.");
                const auto baseCursor = Read<std::uint64_t>(input);
                const auto nextCursor = Read<std::uint64_t>(input);
                const auto count = Read<std::uint32_t>(input);
                if (baseCursor != cursor)
                    throw std::runtime_error("Incremental delta cursor conflict; reload or resynchronize before applying.");
                if (nextCursor < baseCursor || count > MaximumDeltaEntities)
                    throw std::runtime_error("Invalid incremental delta metadata.");

                std::vector<Record> records;
                records.reserve(count);
                std::set<EntityId> seen;
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    Record record;
                    record.id = Read<EntityId>(input);
                    const auto deleted = Read<std::uint8_t>(input);
                    record.deleted = deleted == 1;
                    if (record.id == 0 || deleted > 1 || !seen.insert(record.id).second)
                        throw std::runtime_error("Invalid or duplicate entity in incremental delta.");
                    record.parent = Read<EntityId>(input);
                    const auto size = Read<std::uint64_t>(input);
                    if (record.deleted)
                    {
                        if (record.parent != 0 || size != 0)
                            throw std::runtime_error("Deleted entity record contains unexpected payload.");
                    }
                    else
                    {
                        if (size == 0 || size > MaximumEntityArchiveBytes)
                            throw std::runtime_error("Invalid changed-entity archive size.");
                        std::string bytes(static_cast<std::size_t>(size), '\0');
                        input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                        if (!input) throw std::runtime_error("Truncated changed-entity archive.");
                        record.decoded = std::make_unique<World>();
                        std::istringstream entityInput(bytes, std::ios::in | std::ios::binary);
                        std::string decodeError;
                        if (!serializer.Load(*record.decoded, entityInput, &decodeError))
                            throw std::runtime_error("Changed entity failed validation: " + decodeError);
                        if (record.decoded->EntityCount() != 1 ||
                            !record.decoded->FindEntity(record.id))
                            throw std::runtime_error("Changed-entity archive does not contain exactly its declared entity.");
                    }
                    records.push_back(std::move(record));
                }
                if (input.peek() != std::char_traits<char>::eof())
                    throw std::runtime_error("Unexpected trailing bytes in incremental delta.");

                // Validate all parent targets before mutating the destination.
                for (const auto& record : records)
                {
                    if (record.deleted || record.parent == 0) continue;
                    const bool parentUpdated = seen.count(record.parent) != 0;
                    const auto parentRecord = std::find_if(records.begin(), records.end(),
                        [&](const Record& candidate) { return candidate.id == record.parent; });
                    const bool parentDeleted = parentUpdated && parentRecord != records.end() && parentRecord->deleted;
                    const bool parentWillExist = parentUpdated
                        ? (parentRecord != records.end() && !parentRecord->deleted)
                        : destination.FindEntity(record.parent) != nullptr;
                    if (parentDeleted || !parentWillExist)
                        throw std::runtime_error("Incremental delta references a missing or deleted parent entity.");
                }

                for (const auto& record : records)
                    if (record.deleted) (void)destination.DestroyEntity(record.id);

                for (const auto& record : records)
                {
                    if (record.deleted) continue;
                    const Entity* sourceEntity = record.decoded->FindEntity(record.id);
                    Entity* targetEntity = destination.FindEntity(record.id);
                    if (!targetEntity)
                    {
                        (void)destination.CreateEntity(sourceEntity->name, record.id);
                        targetEntity = destination.FindEntity(record.id);
                        if (!targetEntity ||
                            !record.decoded->CopyEntityComponentsTo(record.id, destination, record.id))
                            throw std::runtime_error("Could not create and populate changed destination entity.");
                    }
                    else if (!destination.ReplaceEntityComponentsFrom(record.id, *record.decoded, record.id))
                    {
                        throw std::runtime_error("Could not replace components for changed entity " + std::to_string(record.id) + ".");
                    }
                    if (!targetEntity) throw std::runtime_error("Destination entity disappeared during delta application.");
                    targetEntity->name = sourceEntity->name;
                    targetEntity->enabled = sourceEntity->enabled;
                }

                for (const auto& record : records)
                {
                    if (record.deleted) continue;
                    const EntityId currentParent = destination.GetParent(record.id);
                    if (currentParent != record.parent &&
                        !destination.SetParent(record.id, record.parent))
                        throw std::runtime_error("Could not apply changed entity hierarchy.");
                }

                cursor = nextCursor;
                return true;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = exception.what();
                return false;
            }
        }

    private:
        template<class T> static void Write(std::ostream& output, const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            output.write(reinterpret_cast<const char*>(&value), sizeof(T));
            if (!output) throw std::runtime_error("Incremental delta write failed.");
        }

        template<class T> static T Read(std::istream& input)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            T value{};
            input.read(reinterpret_cast<char*>(&value), sizeof(T));
            if (!input) throw std::runtime_error("Truncated incremental delta stream.");
            return value;
        }
    };
}
