#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <barrier>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using GPlatform::Events::EventId;
using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-concurrent-forget-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t forgetters = 32;

    {
        PeerStateStore state(journalPath);
        assert(state.CommitProcessedAndReceived(
            "peer-to-forget", "partition", "consumer", "events",
            EventId{41001}, 17));
        assert(state.CommitSent("peer-to-forget", "events", 19));

        // Keep a second peer in the same journal to detect accidental
        // cross-peer deletion while ForgetPeer calls contend on the store.
        assert(state.CommitProcessedAndReceived(
            "peer-to-keep", "partition", "consumer", "events",
            EventId{41002}, 23));
        assert(state.CommitSent("peer-to-keep", "events", 29));

        std::barrier start(static_cast<std::ptrdiff_t>(forgetters));
        std::atomic_size_t completed{0};
        std::vector<std::thread> workers;
        workers.reserve(forgetters);
        for (std::size_t i = 0; i < forgetters; ++i) {
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.ForgetPeer("peer-to-forget")) {
                    completed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) {
            worker.join();
        }

        assert(completed.load(std::memory_order_relaxed) == forgetters);
        assert(!state.ContainsPeer("peer-to-forget"));
        assert(state.LastSequence("peer-to-forget", "partition", "consumer") == 0);
        assert(state.LastSentSequence("peer-to-forget", "events") == 0);
        assert(state.LastReceivedSequence("peer-to-forget", "events") == 0);
        const auto forgottenMetrics = state.RetentionMetrics("peer-to-forget");
        assert(forgottenMetrics.processedScopes == 0);
        assert(forgottenMetrics.topics == 0);
        assert(forgottenMetrics.eventIdentities == 0);
        assert(forgottenMetrics.retainedBytes == 0);

        // Concurrent repeated forget operations must not affect another peer.
        assert(state.Inspect("peer-to-keep", "partition", "consumer",
                             EventId{41002}, 23) == PeerEventDecision::Duplicate);
        assert(state.LastSequence("peer-to-keep", "partition", "consumer") == 23);
        assert(state.LastSentSequence("peer-to-keep", "events") == 29);
        assert(state.LastReceivedSequence("peer-to-keep", "events") == 23);

        // The same peer identity can be enrolled again after its durable
        // ForgetPeer barrier, without resurrecting its earlier event identity.
        assert(state.CommitProcessedAndReceived(
            "peer-to-forget", "partition", "consumer", "events",
            EventId{41003}, 1));
        assert(state.LastSequence("peer-to-forget", "partition", "consumer") == 1);
    }

    // Replay must apply all ForgetPeer records in journal order and preserve
    // the later re-enrolment as well as the unrelated peer's state.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.Inspect("peer-to-forget", "partition", "consumer",
                                 EventId{41001}, 17) == PeerEventDecision::Stale);
        assert(recovered.Inspect("peer-to-forget", "partition", "consumer",
                                 EventId{41003}, 1) == PeerEventDecision::Duplicate);
        assert(recovered.LastReceivedSequence("peer-to-forget", "events") == 1);
        assert(recovered.Inspect("peer-to-keep", "partition", "consumer",
                                 EventId{41002}, 23) == PeerEventDecision::Duplicate);
        assert(recovered.LastSequence("peer-to-keep", "partition", "consumer") == 23);
        assert(recovered.LastSentSequence("peer-to-keep", "events") == 29);
        assert(recovered.LastReceivedSequence("peer-to-keep", "events") == 23);
        assert(recovered.PeerCount() == 2);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
