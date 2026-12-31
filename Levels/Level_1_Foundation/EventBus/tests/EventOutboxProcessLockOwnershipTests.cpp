#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>

using namespace GPlatform::Events;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-outbox-process-lock-ownership-" + std::to_string(nonce) + ".journal");
}

void RemoveJournalArtifacts(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lockPath = path;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
}
}

int main() {
    const auto path = UniqueJournalPath();
    constexpr EventId eventId{0x10CC0};

    OutboxEvent event;
    event.id = eventId;
    event.type = "outbox.process-lock-ownership";
    event.destinationPeer = "ownership-peer";
    event.destinationTopic = "ownership-topic";

    {
        EventOutbox owner(path);
        assert(owner.Append(event));
        assert(owner.Size() == 1);

        // The journal is a single-writer resource. A second in-process
        // EventOutbox instance must fail closed rather than independently
        // replaying stale state and appending conflicting sequence numbers.
        bool rejectedSecondOwner = false;
        try {
            EventOutbox competingOwner(path);
        } catch (const std::runtime_error&) {
            rejectedSecondOwner = true;
        }
        assert(rejectedSecondOwner);

        assert(owner.Acknowledge(eventId));
        assert(owner.Pending().empty());
    }

    // Releasing the first owner must release the OS lease. A fresh instance
    // can then recover the terminal ACK and must not resurrect the event.
    {
        EventOutbox recovered(path);
        assert(recovered.Size() == 0);
        assert(recovered.Pending().empty());
        assert(recovered.Acknowledge(eventId));
        assert(!recovered.Append(event));
    }

    RemoveJournalArtifacts(path);
    return 0;
}
