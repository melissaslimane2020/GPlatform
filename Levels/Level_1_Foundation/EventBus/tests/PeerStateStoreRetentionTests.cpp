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
        ("gplatform-peer-state-retention-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    const auto backupPath = journalPath.string() + ".backup";
    std::filesystem::remove(journalPath);
    std::filesystem::remove(backupPath);

    {
        PeerStateStore state(journalPath);

        // Invalid identities and zero sequence/event identifiers must never
        // mutate durable state.
        const std::string oversized(PeerStateStore::MaxIdentityBytes + 1, 'x');
        assert(!state.CommitProcessed("", "partition", "consumer", EventId{1}, 1));
        assert(!state.CommitProcessed("peer", "partition", "", EventId{1}, 1));
        assert(!state.CommitProcessed("peer", "partition", "consumer", EventId{0}, 1));
        assert(!state.CommitProcessed("peer", "partition", "consumer", EventId{1}, 0));
        assert(!state.CommitProcessed(oversized, "partition", "consumer", EventId{1}, 1));
        assert(!state.CommitSent("peer", "", 1));
        assert(!state.CommitSent("peer", "topic", 0));
        assert(!state.CommitReceived("peer", "topic", 0));
        assert(state.PeerCount() == 0);

        // The combined operation must persist processed identity and transport
        // receive watermark as one journal record and recover both together.
        assert(state.CommitProcessedAndReceived(
            "peer-combined", "partition", "consumer", "topic", EventId{41}, 12));
        assert(state.LastSequence("peer-combined", "partition", "consumer") == 12);
        assert(state.LastReceivedSequence("peer-combined", "topic") == 12);
        assert(state.Inspect("peer-combined", "partition", "consumer", EventId{41}, 12) ==
               PeerEventDecision::Duplicate);
        assert(!state.CommitProcessedAndReceived(
            "peer-combined", "partition", "consumer", "topic", EventId{42}, 11));
        assert(!state.CommitProcessedAndReceived(
            "peer-combined", "partition", "consumer", "topic", EventId{41}, 13));

        // Retention limits are enforced before appending new journal records.
        for (std::size_t i = 0; i < PeerStateStore::MaxTopicsPerPeer; ++i) {
            assert(state.CommitReceived("peer-topics", "topic-" + std::to_string(i), i + 1));
        }
        assert(!state.CommitReceived(
            "peer-topics", "topic-over-limit", PeerStateStore::MaxTopicsPerPeer + 1));

        for (std::size_t i = 0; i < PeerStateStore::MaxScopesPerPeer; ++i) {
            assert(state.CommitProcessed(
                "peer-scopes", "partition-" + std::to_string(i), "consumer",
                EventId{i + 1}, i + 1));
        }
        assert(!state.CommitProcessed(
            "peer-scopes", "partition-over-limit", "consumer",
            EventId{PeerStateStore::MaxScopesPerPeer + 1},
            PeerStateStore::MaxScopesPerPeer + 1));

        const auto topicMetrics = state.RetentionMetrics("peer-topics");
        assert(topicMetrics.topics == PeerStateStore::MaxTopicsPerPeer);
        assert(topicMetrics.processedScopes == 0);
        assert(topicMetrics.retainedBytes > 0);

        const auto scopeMetrics = state.RetentionMetrics("peer-scopes");
        assert(scopeMetrics.processedScopes == PeerStateStore::MaxScopesPerPeer);
        assert(scopeMetrics.eventIdentities == PeerStateStore::MaxScopesPerPeer);
        assert(scopeMetrics.topics == 0);
        assert(scopeMetrics.retainedBytes > 0);

        std::string compactError;
        assert(state.Compact(backupPath, compactError));
        assert(std::filesystem::exists(backupPath));
    }

    {
        PeerStateStore recovered(journalPath);
        assert(recovered.LastSequence("peer-combined", "partition", "consumer") == 12);
        assert(recovered.LastReceivedSequence("peer-combined", "topic") == 12);
        assert(recovered.Inspect("peer-combined", "partition", "consumer", EventId{41}, 12) ==
               PeerEventDecision::Duplicate);
        assert(recovered.RetentionMetrics("peer-topics").topics ==
               PeerStateStore::MaxTopicsPerPeer);
        assert(recovered.RetentionMetrics("peer-scopes").processedScopes ==
               PeerStateStore::MaxScopesPerPeer);
    }

    std::filesystem::remove(backupPath);
    std::filesystem::remove(journalPath);
    return 0;
}
