#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

namespace TestEvents
{
    struct DamageEvent { int entityId = 0; float amount = 0.0f; };
    struct ConflictingDamageEvent { int entityId = 0; float amount = 0.0f; };
    struct LegacyEvent { int value = 0; };
}

namespace GPlatform::Core
{
    template<>
    struct EventSchema<TestEvents::DamageEvent>
    {
        static constexpr bool Defined = true;
        static constexpr std::string_view Name = "game.combat.damage";
        static constexpr std::uint32_t Version = 3;
        static constexpr std::uint32_t MinimumCompatibleVersion = 2;

        static bool Validate(const TestEvents::DamageEvent& event, std::string& error)
        {
            if (event.entityId <= 0) { error = "entityId must be positive"; return false; }
            if (!(event.amount >= 0.0f) || event.amount > 100000.0f)
            { error = "amount must be finite and within [0, 100000]"; return false; }
            return true;
        }
    };

    template<>
    struct EventSchema<TestEvents::ConflictingDamageEvent>
    {
        static constexpr bool Defined = true;
        static constexpr std::string_view Name = "game.combat.damage";
        static constexpr std::uint32_t Version = 1;
        static constexpr std::uint32_t MinimumCompatibleVersion = 1;

        static bool Validate(const TestEvents::ConflictingDamageEvent&, std::string&) { return true; }
    };
}

namespace
{
    void Require(bool condition)
    {
        if (!condition) throw std::runtime_error("Typed event schema assertion failed.");
    }
}

int main()
{
    using namespace GPlatform::Core;
    using TestEvents::DamageEvent;
    using TestEvents::LegacyEvent;

    EventBus bus;
    std::string registrationError;
    Require(bus.RegisterSchema<DamageEvent>(&registrationError));
    Require(registrationError.empty());
    Require(!bus.RegisterSchema<TestEvents::ConflictingDamageEvent>(&registrationError));
    Require(!registrationError.empty());

    int deliveries = 0;
    (void)bus.Subscribe<DamageEvent>([&](const DamageEvent& event)
    {
        Require(event.entityId == 7);
        ++deliveries;
    });

    Require(bus.ValidateSchema(DamageEvent{7, 35.0f}).valid);
    bus.Publish(DamageEvent{7, 35.0f});
    Require(deliveries == 1);

    const auto invalidPayload = bus.ValidateSchema(DamageEvent{0, 35.0f});
    Require(!invalidPayload.valid);
    Require(invalidPayload.message.find("entityId") != std::string::npos);

    bool rejectedPayload = false;
    try { bus.Publish(DamageEvent{7, -1.0f}); }
    catch (const std::invalid_argument&) { rejectedPayload = true; }
    Require(rejectedPayload);
    Require(deliveries == 1);

    bus.PublishVersioned(DamageEvent{7, 10.0f}, 2);
    Require(deliveries == 2);
    bool rejectedVersion = false;
    try { bus.PublishVersioned(DamageEvent{7, 10.0f}, 1); }
    catch (const std::invalid_argument&) { rejectedVersion = true; }
    Require(rejectedVersion);
    Require(deliveries == 2);

    JobSystem jobs;
    Require(jobs.Start(1));
    auto async = bus.PublishVersionedAsync(jobs, DamageEvent{7, 12.0f}, 3);
    async.get();
    Require(deliveries == 3);

    bool asyncRejected = false;
    try { (void)bus.PublishAsync(jobs, DamageEvent{7, -5.0f}); }
    catch (const std::invalid_argument&) { asyncRejected = true; }
    Require(asyncRejected);

    int routed = 0;
    (void)bus.SubscribeRoute<DamageEvent>("combat.damage", "CombatSystem",
        [&](const DamageEvent&) { ++routed; });
    Require(bus.PublishToTarget("combat.damage", "CombatSystem", DamageEvent{7, 5.0f}) == 1);
    Require(routed == 1);

    int legacyDeliveries = 0;
    (void)bus.Subscribe<LegacyEvent>([&](const LegacyEvent&) { ++legacyDeliveries; });
    bus.Publish(LegacyEvent{9});
    Require(legacyDeliveries == 1);

    Require(jobs.Shutdown().completed);
    return 0;
}
