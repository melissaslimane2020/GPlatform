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
        ("gplatform-peer-state-persistence-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    const auto backupPath = journalPath.string() + ".backup";
    std::filesystem::remove(journalPath);
    std::filesystem::remove(backupPath);

    {
        PeerStateStore state(journalPath);
        assert(state.PeerCount() == 1);
        // Forgetting peer-A must not delete peer-B's durable state.
        assert(state.ContainsPeer("peer-B"));
        assert(state.LastSequence("peer-B", "partition-1", "consumer-1") == 2);
        assert(state.LastSentSequence("peer-B", "topic-A") == 3);
        assert(state.LastReceivedSequence("peer-B", "topic-A") == 2);
        assert(!state.ContainsPeer("peer-A"));

        assert(state.CommitProcessed("peer-A", "partition-1", "consumer-1", EventId{11}, 4));
        assert(state.Inspect("peer-A", "partition-1", "consumer-1", EventId{11}, 4) ==
               PeerEventDecision::Duplicate);
        assert(state.Inspect("peer-A", "partition-1", "consumer-1", EventId{11}, 5) ==
               PeerEventDecision::Conflict);
        assert(state.Inspect("peer-A", "partition-1", "consumer-1", EventId{12}, 4) ==
               PeerEventDecision::Stale);
        assert(!state.CommitProcessed("peer-A", "partition-1", "consumer-1", EventId{12}, 4));
        assert(state.LastSequence("peer-A", "partition-1", "consumer-1") == 4);

        // Peer state must be isolated by peer identity even when topic and
        // sequence values overlap. A peer's progress cannot advance or erase
        // another peer's durable replay barrier.
        assert(state.CommitProcessed("peer-B", "partition-1", "consumer-1", EventId{21}, 2));
        assert(state.CommitSent("peer-B", "topic-A", 3));
        assert(state.CommitReceived("peer-B", "topic-A", 2));
        assert(state.LastSequence("peer-B", "partition-1", "consumer-1") == 2);
        assert(state.LastSentSequence("peer-B", "topic-A") == 3);
        assert(state.LastReceivedSequence("peer-B", "topic-A") == 2);
        assert(state.LastSequence("peer-A", "partition-1", "consumer-1") == 4);

        assert(state.CommitSent("peer-A", "topic-A", 9));
        assert(state.CommitReceived("peer-A", "topic-A", 7));
        assert(state.LastSentSequence("peer-A", "topic-A") == 9);
        assert(state.LastReceivedSequence("peer-A", "topic-A") == 7);
        assert(state.CommitSent("peer-A", "topic-A", 9)); // idempotent replay
        assert(!state.CommitSent("peer-A", "topic-A", 8));
        assert(state.CommitReceived("peer-A", "topic-A", 7)); // idempotent replay
        assert(!state.CommitReceived("peer-A", "topic-A", 6));
        assert(state.ContainsPeer("peer-A"));
        assert(state.PeerCount() == 2);

        std::string error;
        assert(state.Compact(backupPath, error));
        assert(std::filesystem::exists(backupPath));
    }

    {
        PeerStateStore recovered(journalPath);
        assert(recovered.ContainsPeer("peer-A"));
        assert(recovered.PeerCount() == 2);
        assert(recovered.Inspect("peer-B", "partition-1", "consumer-1", EventId{21}, 2) ==
               PeerEventDecision::Duplicate);
        assert(recovered.LastSequence("peer-B", "partition-1", "consumer-1") == 2);
        assert(recovered.LastSentSequence("peer-B", "topic-A") == 3);
        assert(recovered.LastReceivedSequence("peer-B", "topic-A") == 2);
        assert(recovered.Inspect("peer-A", "partition-1", "consumer-1", EventId{11}, 4) ==
               PeerEventDecision::Duplicate);
        assert(recovered.LastSequence("peer-A", "partition-1", "consumer-1") == 4);
        assert(recovered.LastSentSequence("peer-A", "topic-A") == 9);
        assert(recovered.LastSequence("peer-B", "partition-1", "consumer-1") == 2);
        assert(recovered.LastReceivedSequence("peer-A", "topic-A") == 7);

        std::string error;
        assert(recovered.RestoreBackup(backupPath, error));
        assert(recovered.Inspect("peer-A", "partition-1", "consumer-1", EventId{11}, 4) ==
               PeerEventDecision::Duplicate);
        assert(recovered.LastSentSequence("peer-A", "topic-A") == 9);
    }

    {
        PeerStateStore state(journalPath);
        assert(state.ForgetPeer("peer-A"));
        assert(!state.ContainsPeer("peer-A"));
        assert(state.PeerCount() == 0);
        assert(state.LastSentSequence("peer-A", "topic-A") == 0);
        assert(state.LastReceivedSequence("peer-A", "topic-A") == 0);
    }

    {
        PeerStateStore recovered(journalPath);
        assert(!recovered.ContainsPeer("peer-A"));
        assert(recovered.ContainsPeer("peer-B"));
        assert(recovered.PeerCount() == 1);
        assert(recovered.LastSequence("peer-B", "partition-1", "consumer-1") == 2);
        assert(recovered.LastSentSequence("peer-B", "topic-A") == 3);
        assert(recovered.LastReceivedSequence("peer-B", "topic-A") == 2);
    }

    std::filesystem::remove(backupPath);
    std::filesystem::remove(journalPath);
    return 0;
}
