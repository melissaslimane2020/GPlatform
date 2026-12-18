#pragma once

#include "GPlatform/Scene/World.hpp"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <functional>
#include <exception>
#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace GPlatform::Scene
{
    using ComponentPropertyValue = std::variant<bool, std::int64_t, std::uint64_t, double, std::string>;

    enum class ComponentPropertyKind : std::uint8_t
    {
        Boolean, SignedInteger, UnsignedInteger, FloatingPoint, String
    };

    struct ComponentPropertyMetadata
    {
        std::string id;
        std::string displayName;
        std::string description;
        ComponentPropertyKind kind = ComponentPropertyKind::String;
        std::optional<ComponentPropertyValue> defaultValue;
        std::optional<double> minimum;
        std::optional<double> maximum;
        std::size_t minimumLength = 0;
        std::size_t maximumLength = std::numeric_limits<std::size_t>::max();
        std::vector<ComponentPropertyValue> allowedValues;
        bool editable = true;
        bool visible = true;
        bool advanced = false;
        bool required = false;
        bool persistent = true;
    };

    struct ComponentTypeMetadata
    {
        std::string id;
        std::string displayName;
        std::string category;
        std::string description;
        std::uint32_t schemaVersion = 1;
        std::type_index nativeType{typeid(void)};
        std::vector<ComponentPropertyMetadata> properties;
    };

    struct DiscoveredComponentType
    {
        std::type_index nativeType{typeid(void)};
        std::optional<ComponentTypeMetadata> metadata;
        std::size_t instanceCount = 0;
    };

    struct InspectedComponentProperty
    {
        ComponentPropertyMetadata metadata;
        std::optional<ComponentPropertyValue> value;
    };

    struct InspectedComponent
    {
        ComponentTypeMetadata metadata;
        std::vector<InspectedComponentProperty> properties;
    };

    using ComponentPropertyMap = std::unordered_map<std::string, ComponentPropertyValue>;

    struct SerializedComponent
    {
        std::string typeId;
        std::uint32_t schemaVersion = 0;
        ComponentPropertyMap properties;
    };

    enum class ComponentSchemaCompatibility : std::uint8_t
    {
        Exact, MigrationAvailable, UnknownComponent, InvalidVersion,
        NewerSchema, MissingMigration
    };

    // Registry metadata is safe to query/register concurrently. World mutation itself
    // remains governed by World ownership/synchronization rules.
    class ComponentReflectionRegistry final
    {
        struct ComponentEntry
        {
            ComponentTypeMetadata metadata;
            std::function<bool(const World&, EntityId)> has;
            std::unordered_map<std::string, std::function<std::optional<ComponentPropertyValue>(const World&, EntityId)>> getters;
            std::unordered_map<std::string, std::function<bool(World&, EntityId, const ComponentPropertyValue&, std::string*)>> setters;
            std::unordered_map<std::string, std::function<bool(World&, EntityId, const ComponentPropertyValue&, std::string*)>> loaders;
        };

    public:
        template<class T>
        [[nodiscard]] bool RegisterComponent(std::string id, std::string displayName,
            std::string category, std::uint32_t schemaVersion = 1, std::string description = {})
        {
            if (id.empty() || displayName.empty() || schemaVersion == 0) return false;
            const std::type_index type(typeid(T));
            std::unique_lock lock(m_mutex);
            if (m_byId.count(id) || m_byType.count(type)) return false;

            ComponentEntry entry;
            entry.metadata.id = std::move(id);
            entry.metadata.displayName = std::move(displayName);
            entry.metadata.category = std::move(category);
            entry.metadata.description = std::move(description);
            entry.metadata.schemaVersion = schemaVersion;
            entry.metadata.nativeType = type;
            entry.has = [](const World& world, EntityId entity) { return world.HasComponent<T>(entity); };
            const std::string key = entry.metadata.id;
            m_byType.emplace(type, key);
            m_byId.emplace(key, std::move(entry));
            return true;
        }

        using MigrationFunction = std::function<bool(ComponentPropertyMap&, std::string*)>;

        // Migrations are deliberately one-version steps. Requiring a contiguous
        // chain prevents a file from being accepted while silently skipping schema
        // transformations.
        [[nodiscard]] bool RegisterMigration(const std::string& componentId,
            std::uint32_t fromVersion, std::uint32_t toVersion, MigrationFunction migration)
        {
            if (fromVersion == 0 || toVersion != fromVersion + 1 || !migration) return false;
            std::unique_lock lock(m_mutex);
            const auto component = m_byId.find(componentId);
            if (component == m_byId.end() || toVersion > component->second.metadata.schemaVersion)
                return false;
            auto& migrations = m_migrations[componentId];
            return migrations.emplace(fromVersion, std::move(migration)).second;
        }

        [[nodiscard]] ComponentSchemaCompatibility CheckCompatibility(
            const std::string& componentId, std::uint32_t serializedVersion) const
        {
            if (serializedVersion == 0) return ComponentSchemaCompatibility::InvalidVersion;
            std::shared_lock lock(m_mutex);
            const auto component = m_byId.find(componentId);
            if (component == m_byId.end()) return ComponentSchemaCompatibility::UnknownComponent;
            const auto currentVersion = component->second.metadata.schemaVersion;
            if (serializedVersion > currentVersion) return ComponentSchemaCompatibility::NewerSchema;
            if (serializedVersion == currentVersion) return ComponentSchemaCompatibility::Exact;
            const auto migrations = m_migrations.find(componentId);
            if (migrations == m_migrations.end()) return ComponentSchemaCompatibility::MissingMigration;
            for (std::uint32_t version = serializedVersion; version < currentVersion; ++version)
                if (migrations->second.find(version) == migrations->second.end())
                    return ComponentSchemaCompatibility::MissingMigration;
            return ComponentSchemaCompatibility::MigrationAvailable;
        }

        // Serializes only explicitly reflected persistent properties. Runtime/native
        // fields are excluded unless the component author registers them.
        [[nodiscard]] std::optional<SerializedComponent> SerializeComponent(
            const World& world, EntityId entity, const std::string& componentId,
            std::string* error = nullptr) const
        {
            if (error) error->clear();
            ComponentEntry entry;
            {
                std::shared_lock lock(m_mutex);
                const auto found = m_byId.find(componentId);
                if (found == m_byId.end())
                {
                    if (error) *error = "Component type is not registered";
                    return std::nullopt;
                }
                entry = found->second;
            }
            if (!world.FindEntity(entity) || !entry.has || !entry.has(world, entity))
            {
                if (error) *error = "Entity does not contain this component";
                return std::nullopt;
            }
            SerializedComponent serialized;
            serialized.typeId = entry.metadata.id;
            serialized.schemaVersion = entry.metadata.schemaVersion;
            for (const auto& property : entry.metadata.properties)
            {
                const auto getter = entry.getters.find(property.id);
                if (!property.persistent) continue;
                if (getter == entry.getters.end()) continue;
                const auto value = getter->second(world, entity);
                if (!value)
                {
                    if (error) *error = "Unable to read reflected property: " + property.id;
                    return std::nullopt;
                }
                serialized.properties.emplace(property.id, *value);
            }
            return serialized;
        }

        // Applies a serialized record to an existing component. The complete record
        // is migrated and validated before any field is changed; unknown fields and
        // missing required fields fail closed instead of being silently discarded.
        [[nodiscard]] bool DeserializeComponent(World& world, EntityId entity,
            const SerializedComponent& serialized, std::string* error = nullptr) const
        {
            if (error) error->clear();
            ComponentEntry entry;
            std::vector<MigrationFunction> migrations;
            {
                std::shared_lock lock(m_mutex);
                const auto found = m_byId.find(serialized.typeId);
                if (found == m_byId.end())
                {
                    if (error) *error = "Serialized component type is not registered";
                    return false;
                }
                entry = found->second;
                if (serialized.schemaVersion == 0 || serialized.schemaVersion > entry.metadata.schemaVersion)
                {
                    if (error) *error = "Serialized component schema version is invalid or newer than this runtime";
                    return false;
                }
                if (serialized.schemaVersion < entry.metadata.schemaVersion)
                {
                    const auto registered = m_migrations.find(serialized.typeId);
                    if (registered == m_migrations.end())
                    {
                        if (error) *error = "No migration path is registered for this component version";
                        return false;
                    }
                    for (std::uint32_t version = serialized.schemaVersion;
                        version < entry.metadata.schemaVersion; ++version)
                    {
                        const auto migration = registered->second.find(version);
                        if (migration == registered->second.end())
                        {
                            if (error) *error = "Component migration chain is incomplete";
                            return false;
                        }
                        migrations.push_back(migration->second);
                    }
                }
            }
            if (!world.FindEntity(entity) || !entry.has || !entry.has(world, entity))
            {
                if (error) *error = "Target entity does not contain the component";
                return false;
            }

            ComponentPropertyMap migrated = serialized.properties;
            try
            {
                for (const auto& migration : migrations)
                    if (!migration(migrated, error)) return false;
            }
            catch (const std::exception& exception)
            {
                if (error) *error = std::string("Component migration threw an exception: ") + exception.what();
                return false;
            }
            catch (...)
            {
                if (error) *error = "Component migration threw an unknown exception";
                return false;
            }

            std::unordered_map<std::string, const ComponentPropertyMetadata*> metadataById;
            for (const auto& property : entry.metadata.properties)
                metadataById.emplace(property.id, &property);
            for (const auto& [propertyId, value] : migrated)
            {
                const auto property = metadataById.find(propertyId);
                if (property == metadataById.end())
                {
                    if (error) *error = "Serialized data contains an unknown property: " + propertyId;
                    return false;
                }
                if (!Validate(*property->second, value, error))
                    return false;
                if (!property->second->persistent || entry.loaders.find(propertyId) == entry.loaders.end())
                {
                    if (error) *error = "Serialized property is not persistent or has no registered loader: " + propertyId;
                    return false;
                }
            }
            for (const auto& property : entry.metadata.properties)
                if (property.required && migrated.find(property.id) == migrated.end())
                {
                    if (error) *error = "Required serialized property is missing: " + property.id;
                    return false;
                }

            std::vector<std::pair<std::string, ComponentPropertyValue>> originals;
            originals.reserve(migrated.size());
            for (const auto& [propertyId, value] : migrated)
            {
                (void)value;
                const auto getter = entry.getters.find(propertyId);
                if (getter == entry.getters.end())
                {
                    if (error) *error = "Serialized property has no registered getter: " + propertyId;
                    return false;
                }
                const auto original = getter->second(world, entity);
                if (!original)
                {
                    if (error) *error = "Unable to snapshot existing property: " + propertyId;
                    return false;
                }
                originals.emplace_back(propertyId, *original);
            }

            std::size_t applied = 0;
            for (const auto& [propertyId, value] : migrated)
            {
                const auto setter = entry.loaders.find(propertyId);
                if (setter != entry.loaders.end() && setter->second(world, entity, value, error))
                {
                    ++applied;
                    continue;
                }
                // Best-effort rollback protects the component from partial application
                // if a world mutation fails after preflight (for example, entity removal).
                for (std::size_t i = 0; i < applied; ++i)
                {
                    const auto& original = originals[i];
                    const auto rollback = entry.loaders.find(original.first);
                    if (rollback != entry.loaders.end())
                        (void)rollback->second(world, entity, original.second, nullptr);
                }
                if (error && error->empty()) *error = "Failed to apply serialized component property";
                return false;
            }
            return true;
        }

        template<class T, class Field>
        [[nodiscard]] bool RegisterProperty(const std::string& componentId,
            ComponentPropertyMetadata metadata, Field T::* member)
        {
            if (metadata.id.empty() || metadata.displayName.empty() || member == nullptr) return false;
            if (!IsSupportedField<Field>()) return false;
            const auto kind = KindOf<Field>();
            if (metadata.kind != kind) return false;
            if ((metadata.minimum && !std::isfinite(*metadata.minimum)) ||
                (metadata.maximum && !std::isfinite(*metadata.maximum)) ||
                (metadata.minimum && metadata.maximum && *metadata.minimum > *metadata.maximum))
                return false;
            if (metadata.minimumLength > metadata.maximumLength) return false;
            if ((metadata.minimum || metadata.maximum) &&
                kind != ComponentPropertyKind::SignedInteger &&
                kind != ComponentPropertyKind::UnsignedInteger &&
                kind != ComponentPropertyKind::FloatingPoint) return false;
            if ((metadata.minimumLength != 0 ||
                metadata.maximumLength != std::numeric_limits<std::size_t>::max()) &&
                kind != ComponentPropertyKind::String) return false;
            if (metadata.defaultValue)
            {
                Field defaultValue{};
                if (!FromValue(*metadata.defaultValue, defaultValue) ||
                    !Validate(metadata, *metadata.defaultValue, nullptr)) return false;
            }
            for (const auto& allowed : metadata.allowedValues)
            {
                Field allowedValue{};
                if (!FromValue(allowed, allowedValue) || !Validate(metadata, allowed, nullptr)) return false;
            }

            std::unique_lock lock(m_mutex);
            const auto found = m_byId.find(componentId);
            if (found == m_byId.end() || found->second.metadata.nativeType != std::type_index(typeid(T)))
                return false;
            auto& entry = found->second;
            if (std::any_of(entry.metadata.properties.begin(), entry.metadata.properties.end(),
                [&](const auto& property) { return property.id == metadata.id; }))
                return false;

            const std::string propertyId = metadata.id;
            entry.getters.emplace(propertyId,
                [member](const World& world, EntityId entity) -> std::optional<ComponentPropertyValue>
                {
                    const T* component = world.GetComponent<T>(entity);
                    if (!component) return std::nullopt;
                    return ToValue(component->*member);
                });
            auto loader = [member, metadata](World& world, EntityId entity,
                const ComponentPropertyValue& value, std::string* error) -> bool
            {
                if (!world.HasComponent<T>(entity))
                {
                    if (error) *error = "Entity does not contain this component";
                    return false;
                }
                Field converted{};
                if (!FromValue(value, converted))
                {
                    if (error) *error = "Property value has an incompatible type or range";
                    return false;
                }
                if (!Validate(metadata, value, error)) return false;
                return world.UpdateComponent<T>(entity,
                    [member, converted = std::move(converted)](T& component) mutable
                    {
                        component.*member = std::move(converted);
                    });
            };
            entry.loaders.emplace(propertyId, loader);
            entry.setters.emplace(propertyId,
                [loader = std::move(loader), metadata](World& world, EntityId entity,
                    const ComponentPropertyValue& value, std::string* error) -> bool
                {
                    if (!metadata.editable)
                    {
                        if (error) *error = "Property is read-only";
                        return false;
                    }
                    return loader(world, entity, value, error);
                });
            entry.metadata.properties.push_back(std::move(metadata));
            return true;
        }

        [[nodiscard]] std::optional<ComponentTypeMetadata> FindComponent(const std::string& id) const
        {
            std::shared_lock lock(m_mutex);
            const auto found = m_byId.find(id);
            if (found == m_byId.end()) return std::nullopt;
            return found->second.metadata;
        }

        [[nodiscard]] std::optional<ComponentTypeMetadata> FindComponent(std::type_index type) const
        {
            std::shared_lock lock(m_mutex);
            const auto typeEntry = m_byType.find(type);
            if (typeEntry == m_byType.end()) return std::nullopt;
            const auto found = m_byId.find(typeEntry->second);
            return found == m_byId.end() ? std::nullopt
                : std::optional<ComponentTypeMetadata>(found->second.metadata);
        }

        [[nodiscard]] std::vector<ComponentTypeMetadata> Components() const
        {
            std::shared_lock lock(m_mutex);
            std::vector<ComponentTypeMetadata> result;
            result.reserve(m_byId.size());
            for (const auto& [id, entry] : m_byId)
            {
                (void)id;
                result.push_back(entry.metadata);
            }
            std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
            return result;
        }

        // Enumerates the actual component pools owned by a World, including native
        // component types that have not yet been given editor/reflection metadata.
        [[nodiscard]] std::vector<DiscoveredComponentType> DiscoverComponents(const World& world) const
        {
            const auto registeredTypes = world.RegisteredComponentTypes();
            std::vector<DiscoveredComponentType> result;
            result.reserve(registeredTypes.size());
            for (const auto type : registeredTypes)
            {
                DiscoveredComponentType discovered;
                discovered.nativeType = type;
                discovered.metadata = FindComponent(type);
                for (const auto& entity : world.GetEntities())
                    if (world.HasComponentType(entity.id, type)) ++discovered.instanceCount;
                result.push_back(std::move(discovered));
            }
            std::sort(result.begin(), result.end(), [](const auto& a, const auto& b)
            {
                const std::string left = a.metadata ? a.metadata->id : a.nativeType.name();
                const std::string right = b.metadata ? b.metadata->id : b.nativeType.name();
                return left < right;
            });
            return result;
        }

        [[nodiscard]] std::vector<ComponentTypeMetadata> FindByName(const std::string& text) const
        {
            const auto all = Components();
            std::vector<ComponentTypeMetadata> result;
            for (const auto& item : all)
                if (ContainsCaseSensitive(item.id, text) || ContainsCaseSensitive(item.displayName, text))
                    result.push_back(item);
            return result;
        }

        [[nodiscard]] std::vector<ComponentTypeMetadata> FindByCategory(const std::string& category) const
        {
            const auto all = Components();
            std::vector<ComponentTypeMetadata> result;
            for (const auto& item : all)
                if (item.category == category) result.push_back(item);
            return result;
        }

        [[nodiscard]] std::vector<ComponentTypeMetadata> FindByProperty(const std::string& propertyId) const
        {
            const auto all = Components();
            std::vector<ComponentTypeMetadata> result;
            for (const auto& item : all)
                if (std::any_of(item.properties.begin(), item.properties.end(),
                    [&](const auto& property) { return property.id == propertyId; }))
                    result.push_back(item);
            return result;
        }

        [[nodiscard]] std::vector<InspectedComponent> InspectEntity(const World& world, EntityId entity) const
        {
            std::vector<ComponentEntry> entries;
            {
                std::shared_lock lock(m_mutex);
                entries.reserve(m_byId.size());
                for (const auto& [id, entry] : m_byId)
                {
                    (void)id;
                    entries.push_back(entry);
                }
            }

            std::vector<InspectedComponent> result;
            if (!world.FindEntity(entity)) return result;
            for (const auto& entry : entries)
            {
                if (!entry.has || !entry.has(world, entity)) continue;
                InspectedComponent inspected;
                inspected.metadata = entry.metadata;
                inspected.properties.reserve(entry.metadata.properties.size());
                for (const auto& property : entry.metadata.properties)
                {
                    const auto getter = entry.getters.find(property.id);
                    InspectedComponentProperty value;
                    value.metadata = property;
                    if (getter != entry.getters.end()) value.value = getter->second(world, entity);
                    inspected.properties.push_back(std::move(value));
                }
                result.push_back(std::move(inspected));
            }
            std::sort(result.begin(), result.end(), [](const auto& a, const auto& b)
            {
                return a.metadata.id < b.metadata.id;
            });
            return result;
        }

        [[nodiscard]] std::optional<ComponentPropertyValue> GetProperty(
            const World& world, EntityId entity, const std::string& componentId,
            const std::string& propertyId) const
        {
            std::function<std::optional<ComponentPropertyValue>(const World&, EntityId)> getter;
            {
                std::shared_lock lock(m_mutex);
                const auto component = m_byId.find(componentId);
                if (component == m_byId.end()) return std::nullopt;
                const auto found = component->second.getters.find(propertyId);
                if (found == component->second.getters.end()) return std::nullopt;
                getter = found->second;
            }
            return getter(world, entity);
        }

        [[nodiscard]] bool SetProperty(World& world, EntityId entity, const std::string& componentId,
            const std::string& propertyId, const ComponentPropertyValue& value,
            std::string* error = nullptr) const
        {
            if (error) error->clear();
            std::function<bool(World&, EntityId, const ComponentPropertyValue&, std::string*)> setter;
            {
                std::shared_lock lock(m_mutex);
                const auto component = m_byId.find(componentId);
                if (component == m_byId.end())
                {
                    if (error) *error = "Component type is not registered";
                    return false;
                }
                const auto found = component->second.setters.find(propertyId);
                if (found == component->second.setters.end())
                {
                    if (error) *error = "Component property is not registered";
                    return false;
                }
                setter = found->second;
            }
            return setter(world, entity, value, error);
        }

        [[nodiscard]] std::size_t ComponentCount() const
        {
            std::shared_lock lock(m_mutex);
            return m_byId.size();
        }

    private:
        mutable std::shared_mutex m_mutex;
        std::unordered_map<std::string, ComponentEntry> m_byId;
        std::unordered_map<std::type_index, std::string> m_byType;
        std::unordered_map<std::string, std::unordered_map<std::uint32_t, MigrationFunction>> m_migrations;

        static bool ContainsCaseSensitive(const std::string& value, const std::string& text)
        {
            return !text.empty() && value.find(text) != std::string::npos;
        }

        template<class T>
        static constexpr bool IsSupportedField()
        {
            using Value = std::remove_cv_t<T>;
            return std::is_same_v<Value, bool> || std::is_same_v<Value, std::string> ||
                (std::is_integral_v<Value> && std::is_signed_v<Value> && !std::is_same_v<Value, bool>) ||
                (std::is_integral_v<Value> && std::is_unsigned_v<Value> && !std::is_same_v<Value, bool>) ||
                (std::is_same_v<Value, float> || std::is_same_v<Value, double>);
        }

        template<class T>
        static constexpr ComponentPropertyKind KindOf()
        {
            using Value = std::remove_cv_t<T>;
            if constexpr (std::is_same_v<Value, bool>) return ComponentPropertyKind::Boolean;
            else if constexpr (std::is_same_v<Value, std::string>) return ComponentPropertyKind::String;
            else if constexpr (std::is_integral_v<Value> && std::is_signed_v<Value>) return ComponentPropertyKind::SignedInteger;
            else if constexpr (std::is_integral_v<Value> && std::is_unsigned_v<Value>) return ComponentPropertyKind::UnsignedInteger;
            else return ComponentPropertyKind::FloatingPoint;
        }

        template<class T>
        static ComponentPropertyValue ToValue(const T& value)
        {
            using Value = std::remove_cv_t<T>;
            if constexpr (std::is_same_v<Value, bool>) return value;
            else if constexpr (std::is_same_v<Value, std::string>) return value;
            else if constexpr (std::is_integral_v<Value> && std::is_signed_v<Value>) return static_cast<std::int64_t>(value);
            else if constexpr (std::is_integral_v<Value> && std::is_unsigned_v<Value>) return static_cast<std::uint64_t>(value);
            else return static_cast<double>(value);
        }

        template<class T>
        static bool FromValue(const ComponentPropertyValue& value, T& result)
        {
            using Value = std::remove_cv_t<T>;
            if constexpr (std::is_same_v<Value, bool>)
            {
                const auto* found = std::get_if<bool>(&value);
                if (!found) return false;
                result = *found;
                return true;
            }
            else if constexpr (std::is_same_v<Value, std::string>)
            {
                const auto* found = std::get_if<std::string>(&value);
                if (!found) return false;
                result = *found;
                return true;
            }
            else if constexpr (std::is_integral_v<Value> && std::is_signed_v<Value>)
            {
                const auto* found = std::get_if<std::int64_t>(&value);
                if (!found || *found < static_cast<std::int64_t>(std::numeric_limits<Value>::lowest()) ||
                    *found > static_cast<std::int64_t>(std::numeric_limits<Value>::max())) return false;
                result = static_cast<Value>(*found);
                return true;
            }
            else if constexpr (std::is_integral_v<Value> && std::is_unsigned_v<Value>)
            {
                const auto* found = std::get_if<std::uint64_t>(&value);
                if (!found || *found > static_cast<std::uint64_t>(std::numeric_limits<Value>::max())) return false;
                result = static_cast<Value>(*found);
                return true;
            }
            else
            {
                const auto* found = std::get_if<double>(&value);
                if (!found || !std::isfinite(*found) ||
                    *found < static_cast<double>(std::numeric_limits<Value>::lowest()) ||
                    *found > static_cast<double>(std::numeric_limits<Value>::max())) return false;
                result = static_cast<Value>(*found);
                return true;
            }
        }

        static std::optional<double> NumericValue(const ComponentPropertyValue& value)
        {
            if (const auto* v = std::get_if<std::int64_t>(&value)) return static_cast<double>(*v);
            if (const auto* v = std::get_if<std::uint64_t>(&value)) return static_cast<double>(*v);
            if (const auto* v = std::get_if<double>(&value)) return *v;
            return std::nullopt;
        }

        static bool Validate(const ComponentPropertyMetadata& metadata,
            const ComponentPropertyValue& value, std::string* error)
        {
            if (!metadata.allowedValues.empty() &&
                std::find(metadata.allowedValues.begin(), metadata.allowedValues.end(), value) == metadata.allowedValues.end())
            {
                if (error) *error = "Property value is not in the allowed set";
                return false;
            }
            if (metadata.kind == ComponentPropertyKind::String)
            {
                const auto* text = std::get_if<std::string>(&value);
                if (!text || text->size() < metadata.minimumLength || text->size() > metadata.maximumLength)
                {
                    if (error) *error = "String property length is outside its allowed range";
                    return false;
                }
            }
            if (const auto number = NumericValue(value))
            {
                if (!std::isfinite(*number) || (metadata.minimum && *number < *metadata.minimum) ||
                    (metadata.maximum && *number > *metadata.maximum))
                {
                    if (error) *error = "Numeric property is outside its allowed range";
                    return false;
                }
            }
            return true;
        }
    };
}
