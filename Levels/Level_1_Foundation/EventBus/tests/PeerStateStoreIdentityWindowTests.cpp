#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

using GPlatform::Events::EventId;
using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-identity-window-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    const auto backupPath = journalPath.string() + ".backup";

    {
        PeerStateStore state(journalPath);

        // Fill the bounded identity window, then append one more event. The
        // oldest identity must be evicted while its sequence replay barrier
        // remains in place.
        for (std::uint64_t sequence = 1;
             sequence <= PeerStateStore::MaxRememberedEventsPerScope + 1;
             ++sequence) {
            assert(state.CommitProcessed(
                "peer-window", "partition", "consumer",
                EventId{100000 + sequence}, sequence));
        }

        const auto newest = static_cast<std::uint64_t>(
            PeerStateStore::MaxRememberedEventsPerScope + 1);
        const auto metrics = state.RetentionMetrics("peer-window");
        assert(metrics.processedScopes == 1);
        assert(metrics.eventIdentities == PeerStateStore::MaxRememberedEventsPerScope);
        assert(state.LastSequence("peer-window", "partition", "consumer") == newest);

        // The evicted identity is no longer a duplicate, but its old sequence
        // cannot be replayed because the durable high-watermark is retained.
        assert(state.Inspect("peer-window", "partition", "consumer",
                             EventId{100001}, 1) == PeerEventDecision::Stale);
        assert(state.Inspect("peer-window", "partition", "consumer",
                             EventId{100000 + newest}, newest) ==
               PeerEventDecision::Duplicate);
        assert(!state.CommitProcessed(
            "peer-window", "partition", "consumer", EventId{200001}, 1));

        std::string error;
        assert(state.Compact(backupPath, error));
    }

    // Compaction and replay must preserve both the bounded deduplication
    // window and the high-watermark for identities that were evicted.
    {
        PeerStateStore recovered(journalPath);
        const auto newest = static_cast<std::uint64_t>(
            PeerStateStore::MaxRememberedEventsPerScope + 1);
        const auto metrics = recovered.RetentionMetrics("peer-window");
        assert(metrics.processedScopes == 1);
        assert(metrics.eventIdentities == PeerStateStore::MaxRememberedEventsPerScope);
        assert(recovered.LastSequence("peer-window", "partition", "consumer") == newest);
        assert(recovered.Inspect("peer-window", "partition", "consumer",
                                 EventId{100001}, 1) == PeerEventDecision::Stale);
        assert(recovered.Inspect("peer-window", "partition", "consumer",
                                 EventId{100000 + newest}, newest) ==
               PeerEventDecision::Duplicate);
        assert(!recovered.CommitProcessed(
            "peer-window", "partition", "consumer", EventId{200002}, newest));
        assert(recovered.CommitProcessed(
            "peer-window", "partition", "consumer", EventId{200003}, newest + 1));
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
