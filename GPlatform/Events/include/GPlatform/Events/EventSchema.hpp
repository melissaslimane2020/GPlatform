#pragma once

#include <cstdint>
#include <exception>
#include <mutex>
#include <string>
#include <string_view>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace GPlatform::Core
{
    // Specialize EventSchema<T> to opt an event into an explicit runtime contract.
    // The C++ event type remains the compile-time payload type.
    template<class Event>
    struct EventSchema
    {
        static constexpr bool Defined = false;
        static constexpr std::string_view Name{};
        static constexpr std::uint32_t Version = 1;
        static constexpr std::uint32_t MinimumCompatibleVersion = 1;
    };

    struct SchemaValidationResult
    {
        bool valid = true;
        std::string message;

        explicit operator bool() const noexcept { return valid; }

        static SchemaValidationResult Success() { return {}; }
        static SchemaValidationResult Failure(std::string reason)
        {
            return {false, std::move(reason)};
        }
    };

    class EventSchemaRegistry final
    {
        struct Entry
        {
            std::type_index payloadType{typeid(void)};
            std::uint32_t version = 0;
            std::uint32_t minimumCompatibleVersion = 0;
        };

    public:
        template<class Event>
        bool Register(std::string* error = nullptr)
        {
            if constexpr (!EventSchema<Event>::Defined)
            {
                if (error) *error = "Event type has no EventSchema specialization.";
                return false;
            }
            else
            {
                static_assert(EventSchema<Event>::Version > 0, "Event schema versions start at 1.");
                static_assert(EventSchema<Event>::MinimumCompatibleVersion > 0 &&
                    EventSchema<Event>::MinimumCompatibleVersion <= EventSchema<Event>::Version,
                    "MinimumCompatibleVersion must be in [1, Version].");
                static_assert(std::is_same_v<decltype(EventSchema<Event>::Validate(
                    std::declval<const Event&>(), std::declval<std::string&>())), bool>,
                    "EventSchema::Validate must return bool and accept (const Event&, std::string&).");

                const std::string name(EventSchema<Event>::Name);
                if (name.empty())
                {
                    if (error) *error = "Event schema name must not be empty.";
                    return false;
                }

                std::scoped_lock lock(m_mutex);
                const auto found = m_entries.find(name);
                if (found != m_entries.end())
                {
                    const bool sameType = found->second.payloadType == std::type_index(typeid(Event));
                    const bool sameContract = found->second.version == EventSchema<Event>::Version &&
                        found->second.minimumCompatibleVersion == EventSchema<Event>::MinimumCompatibleVersion;
                    if (sameType && sameContract) return true;
                    if (error) *error = "Event schema identity is already registered with a different payload type or version contract: " + name;
                    return false;
                }

                m_entries.emplace(name, Entry{std::type_index(typeid(Event)),
                    EventSchema<Event>::Version, EventSchema<Event>::MinimumCompatibleVersion});
                return true;
            }
        }

        template<class Event>
        SchemaValidationResult Validate(const Event& event, std::uint32_t incomingVersion) const
        {
            if constexpr (!EventSchema<Event>::Defined)
            {
                (void)event;
                (void)incomingVersion;
                return SchemaValidationResult::Success();
            }
            else
            {
                std::string registrationError;
                if (!const_cast<EventSchemaRegistry*>(this)->Register<Event>(&registrationError))
                    return SchemaValidationResult::Failure(std::move(registrationError));

                if (incomingVersion < EventSchema<Event>::MinimumCompatibleVersion ||
                    incomingVersion > EventSchema<Event>::Version)
                    return SchemaValidationResult::Failure(
                        "Incompatible event schema version for '" + std::string(EventSchema<Event>::Name) +
                        "': received " + std::to_string(incomingVersion) +
                        ", supported range is [" +
                        std::to_string(EventSchema<Event>::MinimumCompatibleVersion) + ", " +
                        std::to_string(EventSchema<Event>::Version) + "].");

                std::string payloadError;
                bool valid = false;
                try
                {
                    valid = EventSchema<Event>::Validate(event, payloadError);
                }
                catch (const std::exception& exception)
                {
                    return SchemaValidationResult::Failure(
                        "Event schema validator threw for '" + std::string(EventSchema<Event>::Name) +
                        "': " + exception.what());
                }
                catch (...)
                {
                    return SchemaValidationResult::Failure(
                        "Event schema validator threw an unknown exception for '" +
                        std::string(EventSchema<Event>::Name) + "'.");
                }

                if (!valid)
                {
                    if (payloadError.empty()) payloadError = "Payload validation failed.";
                    return SchemaValidationResult::Failure(
                        "Invalid payload for event schema '" + std::string(EventSchema<Event>::Name) +
                        "': " + payloadError);
                }
                return SchemaValidationResult::Success();
            }
        }

    private:
        mutable std::mutex m_mutex;
        std::unordered_map<std::string, Entry> m_entries;
    };
}
