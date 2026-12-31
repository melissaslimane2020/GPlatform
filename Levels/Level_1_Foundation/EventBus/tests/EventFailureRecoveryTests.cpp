#include <GPlatform/Events/Events.hpp>
#include <GPlatform/Events/EventFailureHandler.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <vector>

struct FaultEvent {};

int main()
{
    using namespace GPlatform::Events;

    // A failing subscriber must not prevent later subscribers from receiving
    // the same event, and the publish result must preserve the listener failure.
    EventBus bus;
    bus.Router().SetAllowUnregisteredLocal(true);
    int afterFailure = 0;
    auto bad = bus.Subscribe<FaultEvent>([](const FaultEvent&) {
        throw std::runtime_error("injected listener failure");
    });
    auto good = bus.Subscribe<FaultEvent>([&](const FaultEvent&) {
        ++afterFailure;
    });

    const auto published = bus.Publish(FaultEvent{});
    assert(published.status == EventStatus::ListenerFailed);
    assert(published.delivered == 1);
    assert(afterFailure == 1);

    // The in-memory dead-letter queue enforces its capacity and retains the
    // first failure rather than silently overwriting it.
    DeadLetterQueue queue(1);
    const auto memoryId = NextEventId();
    assert(queue.Push(DeadLetter{memoryId, "FaultEvent", published.message, 1}));
    assert(!queue.Push(DeadLetter{NextEventId(), "FaultEvent", "capacity", 1}));
    assert(queue.Size() == 1);
    assert(queue.Snapshot().front().id == memoryId);

    bad.Reset();
    good.Reset();
    assert(bus.ShutdownForStatus(std::chrono::seconds(2)) == EventShutdownStatus::Stopped);

    // Persistent failure handling must reject successful results and invalid
    // identities, durably record a real failure, and preserve it across reopen.
    const auto root = std::filesystem::temp_directory_path() /
        ("gplatform-event-failure-recovery-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    const auto storePath = root / "deadletters.journal";
    const auto persistentId = NextEventId();
    const std::vector<std::byte> payload{std::byte{0x11}, std::byte{0x22}, std::byte{0x33}};

    {
        EventDeadLetterStore store(storePath);
        EventFailureHandler handler(store);
        const auto success = EventResult{EventStatus::Delivered, 1, {}, 7};
        assert(!handler.Handle(persistentId, "FaultEvent", success, 1, payload));
        assert(!handler.Handle(EventId{}, "FaultEvent",
            EventResult::Failure(EventStatus::ListenerFailed, "invalid id"), 1, payload));
        assert(!handler.Handle(persistentId, "",
            EventResult::Failure(EventStatus::ListenerFailed, "empty type"), 1, payload));

        const auto failure = EventResult::Failure(
            EventStatus::ListenerFailed, "listener failed during dispatch");
        assert(handler.Handle(persistentId, "FaultEvent", failure, 3, payload));
        // Put is an upsert for an existing dead-letter identity; it must not\n        // create a second active record for the same event.\n        assert(handler.Handle(persistentId, "FaultEvent", failure, 3, payload));
        assert(store.Size() == 1);

        const auto stored = store.Snapshot();
        assert(stored.size() == 1);
        assert(stored.front().id == persistentId);
        assert(stored.front().type == "FaultEvent");
        assert(stored.front().reason == "listener failed during dispatch");
        assert(stored.front().attempts == 3);
        assert(stored.front().payload == payload);
    }

    {
        EventDeadLetterStore recovered(storePath);
        const auto restored = recovered.Snapshot();
        assert(restored.size() == 1);
        assert(restored.front().id == persistentId);
        assert(restored.front().type == "FaultEvent");
        assert(restored.front().reason == "listener failed during dispatch");
        assert(restored.front().attempts == 3);
        assert(restored.front().payload == payload);
    }

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    return 0;
}
