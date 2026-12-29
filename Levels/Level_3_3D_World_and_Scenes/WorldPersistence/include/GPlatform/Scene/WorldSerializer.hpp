#pragma once
#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include <istream>
#include <ostream>
#include <sstream>
#include <cstring>
#include <set>

namespace GPlatform::Scene
{
    // Binary, explicitly registered ECS persistence. Component names are stable
    // schema identifiers; C++ RTTI names are never written to disk.
    class WorldSerializer final
    {
    public:
        static constexpr std::uint32_t CurrentFormatVersion = 1;
        static constexpr std::uint32_t MaximumRecords = 1'000'000;
        using Bytes = std::string;

        template<class T, class Encode, class Decode>
        void Register(std::string stableName, std::uint32_t schemaVersion,
            Encode encode, Decode decode)
        {
            if (stableName.empty() || schemaVersion == 0)
                throw std::invalid_argument("Component schema name and version are required");
            const auto type = std::type_index(typeid(T));
            if (m_byType.count(type) || m_byName.count(stableName))
                throw std::invalid_argument("Duplicate ECS component serializer registration");
            Codec codec;
            codec.type = type;
            codec.name = std::move(stableName);
            codec.version = schemaVersion;
            codec.encode = [fn = std::move(encode)](const World& world, EntityId id)
            {
                std::ostringstream stream(std::ios::out | std::ios::binary);
                const auto* value = world.GetComponent<T>(id);
                if (!value) throw std::runtime_error("Component disappeared during serialization");
                fn(stream, *value);
                if (!stream) throw std::runtime_error("Component encoder failed");
                return stream.str();
            };
            codec.decode = [fn = std::move(decode)](World& world, EntityId id, const Bytes& bytes, std::uint32_t version)
            {
                std::istringstream stream(bytes, std::ios::in | std::ios::binary);
                T value = fn(stream, version);
                if (!stream || stream.peek() != std::char_traits<char>::eof())
                    throw std::runtime_error("Component payload is malformed or has trailing bytes");
                world.AddComponent<T>(id, std::move(value));
            };
            m_byName.emplace(codec.name, type);
            m_byType.emplace(type, std::move(codec));
        }

        template<class T>
        void RegisterBinary(std::string stableName, std::uint32_t schemaVersion = 1)
        {
            static_assert(std::is_trivially_copyable_v<T>,
                "RegisterBinary is only valid for trivially-copyable, ABI-stable component layouts");
            Register<T>(std::move(stableName), schemaVersion,
                [](std::ostream& out, const T& value) {
                    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
                },
                [](std::istream& in, std::uint32_t) {
                    T value{};
                    in.read(reinterpret_cast<char*>(&value), sizeof(T));
                    if (!in) throw std::runtime_error("Truncated binary component");
                    return value;
                });
        }

        // Migration callbacks transform payload bytes from one schema version to
        // the next. Every intermediate version must have an explicitly registered step.
        template<class T, class Migration>
        void RegisterMigration(std::uint32_t fromVersion, Migration migration)
        {
            const auto found = m_byType.find(std::type_index(typeid(T)));
            if (found == m_byType.end() || fromVersion == 0 ||
                fromVersion >= found->second.version)
                throw std::invalid_argument("Invalid component migration registration");
            auto& steps = found->second.migrations;
            if (!steps.emplace(fromVersion, std::move(migration)).second)
                throw std::invalid_argument("Duplicate component migration step");
        }

        [[nodiscard]] bool Save(const World& world, std::ostream& output, std::string* error = nullptr) const
        {
            try
            {
                const auto types = world.RegisteredComponentTypes();
                if (world.EntityCount() > MaximumRecords)
                    throw std::runtime_error("ECS entity count exceeds safety limit");
                Write(output, std::uint32_t{0x47504353}); // GPCS
                Write(output, CurrentFormatVersion);
                Write(output, static_cast<std::uint32_t>(world.EntityCount()));
                for (const auto& entity : world.GetEntities())
                {
                    Write(output, entity.id);
                    WriteString(output, entity.name);
                    Write(output, static_cast<std::uint8_t>(entity.enabled ? 1 : 0));
                    Write(output, world.GetParent(entity.id));
                    std::vector<const Codec*> present;
                    for (const auto type : types)
                    {
                        if (!world.HasComponentType(entity.id, type)) continue;
                        const auto codec = m_byType.find(type);
                        if (codec == m_byType.end())
                            throw std::runtime_error("World contains an unregistered component type");
                        present.push_back(&codec->second);
                    }
                    if (present.size() > MaximumRecords)
                        throw std::runtime_error("ECS component count exceeds safety limit");
                    Write(output, static_cast<std::uint32_t>(present.size()));
                    for (const Codec* codec : present)
                    {
                        const Bytes payload = codec->encode(world, entity.id);
                        WriteString(output, codec->name);
                        Write(output, codec->version);
                        Write(output, static_cast<std::uint64_t>(payload.size()));
                        output.write(payload.data(), static_cast<std::streamsize>(payload.size()));
                        if (!output) throw std::runtime_error("Failed writing component payload");
                    }
                }
                if (!output) throw std::runtime_error("Failed writing ECS archive");
                return true;
            }
            catch (const std::exception& exception) { if (error) *error = exception.what(); return false; }
        }

        // Loads into a staging World and swaps only after the complete archive has
        // validated. Existing world state remains untouched on malformed input.
        [[nodiscard]] bool Load(World& destination, std::istream& input, std::string* error = nullptr) const
        {
            try
            {
                if (Read<std::uint32_t>(input) != 0x47504353)
                    throw std::runtime_error("Invalid ECS archive signature");
                const auto format = Read<std::uint32_t>(input);
                if (format != CurrentFormatVersion)
                    throw std::runtime_error("Unsupported ECS archive format version");
                const auto count = Read<std::uint32_t>(input);
                if (count > MaximumRecords) throw std::runtime_error("ECS entity count exceeds safety limit");
                World candidate;
                std::vector<std::pair<EntityId, EntityId>> parents;
                for (std::uint32_t i = 0; i < count; ++i)
                {
                    const EntityId id = Read<EntityId>(input);
                    if (id == 0 || candidate.FindEntity(id))
                        throw std::runtime_error("Duplicate or invalid entity identifier");
                    const std::string name = ReadString(input);
                    const auto enabled = Read<std::uint8_t>(input);
                    const EntityId parent = Read<EntityId>(input);
                    const auto componentCount = Read<std::uint32_t>(input);
                    if (enabled > 1 || componentCount > MaximumRecords)
                        throw std::runtime_error("Invalid entity metadata");
                    candidate.CreateEntity(name, id);
                    candidate.FindEntity(id)->enabled = enabled != 0;
                    if (parent) parents.emplace_back(id, parent);
                    std::set<std::string> seen;
                    for (std::uint32_t c = 0; c < componentCount; ++c)
                    {
                        const std::string nameKey = ReadString(input);
                        const auto storedVersion = Read<std::uint32_t>(input);
                        const auto payloadSize = Read<std::uint64_t>(input);
                        if (payloadSize > 64ull * 1024ull * 1024ull)
                            throw std::runtime_error("Component payload exceeds 64 MiB");
                        if (!seen.insert(nameKey).second)
                            throw std::runtime_error("Duplicate component in entity record");
                        const auto registered = m_byName.find(nameKey);
                        if (registered == m_byName.end())
                            throw std::runtime_error("Archive requires an unregistered component schema: " + nameKey);
                        const Codec& codec = m_byType.at(registered->second);
                        if (storedVersion == 0 || storedVersion > codec.version)
                            throw std::runtime_error("Unsupported component schema version: " + nameKey);
                        Bytes payload(static_cast<std::size_t>(payloadSize), '\0');
                        input.read(payload.data(), static_cast<std::streamsize>(payload.size()));
                        if (!input) throw std::runtime_error("Truncated component payload");
                        std::uint32_t version = storedVersion;
                        while (version < codec.version)
                        {
                            const auto step = codec.migrations.find(version);
                            if (step == codec.migrations.end())
                                throw std::runtime_error("Missing component migration for schema: " + nameKey);
                            payload = step->second(payload);
                            ++version;
                        }
                        codec.decode(candidate, id, payload, codec.version);
                    }
                }
                for (const auto& [child, parent] : parents)
                    if (!candidate.SetParent(child, parent))
                        throw std::runtime_error("Invalid or cyclic entity parent relationship");
                if (input.peek() != std::char_traits<char>::eof())
                    throw std::runtime_error("Unexpected trailing bytes in ECS archive");
                auto* const destinationEvents = destination.GetEventBus();
                destination = std::move(candidate);
                destination.SetEventBus(destinationEvents);
                return true;
            }
            catch (const std::exception& exception) { if (error) *error = exception.what(); return false; }
        }

        // Portable field-wise codec for TransformComponent avoids serializing padding.
        void RegisterCoreComponents()
        {
            if (!m_byType.count(std::type_index(typeid(TransformComponent))))
                Register<TransformComponent>("gplatform.transform", 1,
                    [](std::ostream& out, const TransformComponent& value) {
                        for (float v : value.position) Write(out, v);
                        for (float v : value.rotation) Write(out, v);
                        for (float v : value.scale) Write(out, v);
                    },
                    [](std::istream& in, std::uint32_t) {
                        TransformComponent value;
                        for (float& v : value.position) v = Read<float>(in);
                        for (float& v : value.rotation) v = Read<float>(in);
                        for (float& v : value.scale) v = Read<float>(in);
                        return value;
                    });
        }

    private:
        struct Codec
        {
            std::type_index type{typeid(void)};
            std::string name;
            std::uint32_t version = 0;
            std::function<Bytes(const World&, EntityId)> encode;
            std::function<void(World&, EntityId, const Bytes&, std::uint32_t)> decode;
            std::map<std::uint32_t, std::function<Bytes(const Bytes&)>> migrations;
        };
        std::unordered_map<std::type_index, Codec> m_byType;
        std::unordered_map<std::string, std::type_index> m_byName;

        template<class T> static void Write(std::ostream& out, const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            out.write(reinterpret_cast<const char*>(&value), sizeof(T));
            if (!out) throw std::runtime_error("ECS archive write failed");
        }
        template<class T> static T Read(std::istream& in)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            T value{};
            in.read(reinterpret_cast<char*>(&value), sizeof(T));
            if (!in) throw std::runtime_error("Truncated ECS archive");
            return value;
        }
        static void WriteString(std::ostream& out, const std::string& value)
        {
            if (value.size() > 16ull * 1024ull * 1024ull)
                throw std::runtime_error("ECS string exceeds 16 MiB");
            Write(out, static_cast<std::uint32_t>(value.size()));
            out.write(value.data(), static_cast<std::streamsize>(value.size()));
            if (!out) throw std::runtime_error("ECS string write failed");
        }
        static std::string ReadString(std::istream& in)
        {
            const auto size = Read<std::uint32_t>(in);
            if (size > 16u * 1024u * 1024u) throw std::runtime_error("ECS string exceeds 16 MiB");
            std::string value(size, '\0');
            in.read(value.data(), static_cast<std::streamsize>(size));
            if (!in) throw std::runtime_error("Truncated ECS string");
            return value;
        }
    };
}
