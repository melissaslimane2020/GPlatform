#include <GPlatform/Events/Events.hpp>
#include <algorithm>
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

    // A listener failure is scoped to one publication. The same bus remains
    // usable and reports an independent result for the next publication.
    const auto subsequent = bus.Publish(FaultEvent{});
    assert(subsequent.status == EventStatus::ListenerFailed);
    assert(subsequent.delivered == 1);
    assert(afterFailure == 2);

    // The in-memory dead-letter queue enforces its capacity and retains the
    // first failure rather than silently overwriting it.
    DeadLetterQueue queue(1);
    const auto memoryId = NextEventId();
    assert(queue.Push(DeadLetter{memoryId, "FaultEvent", published.message, 1}));
    assert(!queue.Push(DeadLetter{NextEventId(), "FaultEvent", "capacity", 1}));
    assert(queue.Size() == 1);
    assert(queue.Snapshot().front().id == memoryId);

    // Exercise the public failure-handler path rather than only constructing
    // dead letters directly. Accepted results and invalid identities must not
    // be recorded; an empty failure message receives the stable fallback.
    DeadLetterQueue handledQueue(2);
    EventFailureHandler memoryHandler(handledQueue);
    const auto accepted = EventResult{EventStatus::Delivered, 1, {}, 8};
    assert(!memoryHandler.Handle(NextEventId(), "FaultEvent", accepted, 1));
    assert(!memoryHandler.Handle(EventId{}, "FaultEvent",
        EventResult::Failure(EventStatus::ListenerFailed, "invalid id"), 1));
    assert(!memoryHandler.Handle(NextEventId(), "", published, 1));
    const auto handledId = NextEventId();
    const auto emptyDiagnostic = EventResult::Failure(EventStatus::ListenerFailed, "");
    assert(memoryHandler.Handle(handledId, "FaultEvent", emptyDiagnostic, 2));
    const auto handled = handledQueue.Snapshot();
    assert(handled.size() == 1);
    assert(handled.front().id == handledId);
    assert(handled.front().type == "FaultEvent");
    assert(handled.front().reason == "delivery_failed");
    assert(handled.front().attempts == 2);

    // A full queue must be reported as a failed persistence operation; the
    // handler must not claim that a rejected record was retained.
    DeadLetterQueue fullQueue(1);
    assert(fullQueue.Push(DeadLetter{NextEventId(), "ExistingEvent", "retained", 1}));
    EventFailureHandler fullHandler(fullQueue);
    assert(!fullHandler.Handle(NextEventId(), "FaultEvent", published, 1));
    assert(fullQueue.Size() == 1);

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
    const std::vector<std::byte> replacementPayload{
        std::byte{0x44}, std::byte{0x55}, std::byte{0x66}, std::byte{0x77}};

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

        // Repeated delivery of the same event identity is an upsert, not a
        // second active record. The newest failure metadata and payload win.
        const auto replacementFailure = EventResult::Failure(
            EventStatus::ListenerFailed, "listener failed after retry");
        assert(handler.Handle(
            persistentId, "FaultEvent", replacementFailure, 4, replacementPayload));
        assert(store.Size() == 1);

        const auto stored = store.Snapshot();
        assert(stored.size() == 1);
        assert(stored.front().id == persistentId);
        assert(stored.front().type == "FaultEvent");
        assert(stored.front().reason == "listener failed after retry");
        assert(stored.front().attempts == 4);
        assert(stored.front().payload == replacementPayload);
        assert(store.Metrics().retainedPayloadBytes == replacementPayload.size());

        // Redrive callbacks execute without holding the store mutex: a callback
        // can inspect the store, and a failed attempt must leave the letter intact.
        const auto retryId = NextEventId();
        DeadLetter retryLetter;
        retryLetter.id = retryId;
        retryLetter.type = "RetryEvent";
        retryLetter.reason = "initial delivery failure";
        retryLetter.attempts = 1;
        assert(store.Put(retryLetter));

        bool callbackObservedRecord = false;
        assert(!store.Retry(retryId, [&](const DeadLetter& candidate) {
            const auto duringRetry = store.Snapshot();
            callbackObservedRecord = candidate.id == retryId &&
                std::any_of(duringRetry.begin(), duringRetry.end(),
                    [&](const DeadLetter& item) { return item.id == retryId; });
            return false;
        }));
        assert(callbackObservedRecord);
        assert(store.Size() == 2);

        // Exceptions from a redrive callback are converted into a failed
        // attempt, preserving the original durable record for later retry.
        assert(!store.Retry(retryId, [](const DeadLetter&) -> bool {
            throw std::runtime_error("injected redrive exception");
        }));
        assert(store.Size() == 2);

        // A successful redrive removes only its matching unchanged record.
        assert(store.Retry(retryId, [&](const DeadLetter& candidate) {
            return candidate.id == retryId &&
                candidate.reason == "initial delivery failure";
        }));
        assert(store.Size() == 1);
        assert(store.RedriveHistory(retryId).size() == 6);
        assert(store.RedriveHistory(retryId).back().action == "redrive_succeeded");
    }

    {
        EventDeadLetterStore recovered(storePath);
        const auto restored = recovered.Snapshot();
        assert(restored.size() == 1);
        assert(restored.front().id == persistentId);
        assert(restored.front().type == "FaultEvent");
        assert(restored.front().reason == "listener failed after retry");
        assert(restored.front().attempts == 4);
        assert(restored.front().payload == replacementPayload);
        assert(recovered.Metrics().retainedPayloadBytes == replacementPayload.size());

        // Redrive audit entries survive reopening independently of active letters.
        const auto redriveHistory = recovered.RedriveHistory(retryId);
        assert(redriveHistory.size() == 6);
        assert(redriveHistory[0].action == "redrive_started");
        assert(redriveHistory[1].action == "redrive_failed");
        assert(redriveHistory[2].action == "redrive_started");
        assert(redriveHistory[3].action == "redrive_failed");
        assert(redriveHistory[4].action == "redrive_started");
        assert(redriveHistory[5].action == "redrive_succeeded");
    }

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    return 0;
}
