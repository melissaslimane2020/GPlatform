#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>

using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-topic-capacity-" + std::to_string(stamp) + ".journal");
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

        // The topic budget is shared by sent and received watermarks. Fill it
        // through the sent side, then prove a received update for an existing
        // topic consumes no additional topic slot.
        for (std::size_t i = 0; i < PeerStateStore::MaxTopicsPerPeer; ++i) {
            const auto topic = "topic-" + std::to_string(i);
            assert(state.CommitSent("capacity-peer", topic,
                                    static_cast<std::uint64_t>(i + 1)));
        }
        assert(state.CommitReceived("capacity-peer", "topic-0", 1));

        // A new topic must be rejected once the shared per-peer topic budget
        // is full, and rejection must leave the existing high-watermarks intact.
        assert(!state.CommitReceived("capacity-peer", "topic-over-limit", 1));
        assert(!state.CommitSent("capacity-peer", "topic-over-limit", 1));
        assert(state.LastSentSequence("capacity-peer", "topic-0") == 1);
        assert(state.LastReceivedSequence("capacity-peer", "topic-0") == 1);
        assert(state.LastSentSequence(
                   "capacity-peer",
                   "topic-" + std::to_string(PeerStateStore::MaxTopicsPerPeer - 1)) ==
               PeerStateStore::MaxTopicsPerPeer);
        const auto metrics = state.RetentionMetrics("capacity-peer");
        assert(metrics.topics == PeerStateStore::MaxTopicsPerPeer);

        // An idempotent update to an existing topic remains valid at capacity.
        assert(state.CommitSent("capacity-peer", "topic-0", 1));
        assert(state.CommitReceived("capacity-peer", "topic-0", 1));
    }

    // Capacity accounting must be reconstructed from the durable journal.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.PeerCount() == 1);
        assert(recovered.RetentionMetrics("capacity-peer").topics ==
               PeerStateStore::MaxTopicsPerPeer);
        assert(recovered.LastSentSequence("capacity-peer", "topic-0") == 1);
        assert(recovered.LastReceivedSequence("capacity-peer", "topic-0") == 1);
        assert(!recovered.CommitSent("capacity-peer", "topic-after-restart", 1));
        assert(!recovered.CommitReceived("capacity-peer", "topic-after-restart", 1));
        assert(recovered.RetentionMetrics("capacity-peer").topics ==
               PeerStateStore::MaxTopicsPerPeer);
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
