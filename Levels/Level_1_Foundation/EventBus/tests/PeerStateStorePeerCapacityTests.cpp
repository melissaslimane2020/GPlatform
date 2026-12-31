#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>

using GPlatform::Events::EventId;
using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-peer-capacity-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    auto backupPath = journalPath;
    backupPath += ".backup";
    auto lockPath = journalPath;
    lockPath += ".lock";

    {
        PeerStateStore state(journalPath);

        // The global peer budget is shared by processed scopes and transport
        // watermarks. Populate it through the sent-watermark path.
        for (std::size_t i = 0; i < PeerStateStore::MaxPeers; ++i) {
            const auto peer = "capacity-peer-" + std::to_string(i);
            assert(state.CommitSent(peer, "events", 1));
        }
        assert(state.PeerCount() == PeerStateStore::MaxPeers);

        // At capacity, an existing peer may advance its watermark, but no
        // operation may introduce a new peer through another state category.
        assert(state.CommitSent("capacity-peer-0", "events", 2));
        assert(state.CommitReceived("capacity-peer-0", "events", 1));
        assert(!state.CommitReceived("peer-over-limit", "events", 1));
        assert(!state.CommitSent("peer-over-limit", "events", 1));
        assert(!state.CommitProcessed(
            "peer-over-limit", "partition", "consumer", EventId{1}, 1));
        assert(!state.CommitProcessedAndReceived(
            "peer-over-limit", "partition", "consumer", "events", EventId{1}, 1));
        assert(state.PeerCount() == PeerStateStore::MaxPeers);
        assert(state.LastSentSequence("capacity-peer-0", "events") == 2);
        assert(state.LastReceivedSequence("capacity-peer-0", "events") == 1);

        // Capacity rejection must not poison an existing peer's later writes.
        assert(state.CommitProcessed(
            "capacity-peer-0", "partition", "consumer", EventId{10}, 1));
        assert(state.PeerCount() == PeerStateStore::MaxPeers);
    }

    // The global peer count and the rejected peer's absence must survive replay.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.PeerCount() == PeerStateStore::MaxPeers);
        assert(recovered.LastSentSequence("capacity-peer-0", "events") == 2);
        assert(recovered.LastReceivedSequence("capacity-peer-0", "events") == 1);
        assert(recovered.LastSequence("capacity-peer-0", "partition", "consumer") == 1);
        assert(!recovered.ContainsPeer("peer-over-limit"));
        assert(!recovered.CommitSent("peer-after-restart", "events", 1));
        assert(recovered.PeerCount() == PeerStateStore::MaxPeers);
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
