#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <barrier>
#include <cassert>
#include <chrono>
#include <cstdint>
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
        ("gplatform-peer-state-duplicate-commit-race-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t contenderCount = 48;
    constexpr std::size_t sequenceVariants = 4;
    constexpr std::uint64_t firstSequence = 700;

    std::uint64_t winningSequence = 0;
    std::size_t successfulCalls = 0;

    {
        PeerStateStore state(journalPath);
        std::barrier start(static_cast<std::ptrdiff_t>(contenderCount));
        std::atomic_size_t successes{0};
        std::atomic_uint64_t winner{0};
        std::vector<std::thread> workers;
        workers.reserve(contenderCount);

        // Every contender commits the same event identity, but one of four
        // sequence values. Exactly one sequence may establish the identity;
        // same-sequence retries are idempotent and conflicting retries fail.
        for (std::size_t i = 0; i < contenderCount; ++i) {
            workers.emplace_back([&, i] {
                const auto sequence = firstSequence + (i % sequenceVariants);
                start.arrive_and_wait();
                if (state.CommitProcessedAndReceived(
                        "duplicate-race-peer", "partition", "consumer", "topic",
                        EventId{88001}, sequence)) {
                    successes.fetch_add(1, std::memory_order_relaxed);
                    auto expected = std::uint64_t{0};
                    winner.compare_exchange_strong(
                        expected, sequence, std::memory_order_relaxed);
                }
            });
        }

        for (auto& worker : workers) worker.join();

        winningSequence = winner.load(std::memory_order_relaxed);
        successfulCalls = successes.load(std::memory_order_relaxed);
        assert(winningSequence >= firstSequence);
        assert(winningSequence < firstSequence + sequenceVariants);

        // Each sequence variant has the same number of contenders. The
        // winning group is idempotent; all other groups conflict.
        assert(successfulCalls == contenderCount / sequenceVariants);
        assert(state.LastSequence("duplicate-race-peer", "partition", "consumer") ==
               winningSequence);
        assert(state.LastReceivedSequence("duplicate-race-peer", "topic") ==
               winningSequence);
        assert(state.Inspect("duplicate-race-peer", "partition", "consumer",
                             EventId{88001}, winningSequence) ==
               PeerEventDecision::Duplicate);

        for (std::size_t variant = 0; variant < sequenceVariants; ++variant) {
            const auto sequence = firstSequence + variant;
            const auto expected = sequence == winningSequence
                ? PeerEventDecision::Duplicate
                : PeerEventDecision::Conflict;
            assert(state.Inspect("duplicate-race-peer", "partition", "consumer",
                                 EventId{88001}, sequence) == expected);
        }
        assert(state.PeerCount() == 1);
    }

    // The journal must preserve the single winning identity/sequence pair,
    // including its received watermark, across process-style reconstruction.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.PeerCount() == 1);
        assert(recovered.LastSequence("duplicate-race-peer", "partition", "consumer") ==
               winningSequence);
        assert(recovered.LastReceivedSequence("duplicate-race-peer", "topic") ==
               winningSequence);
        assert(recovered.Inspect("duplicate-race-peer", "partition", "consumer",
                                 EventId{88001}, winningSequence) ==
               PeerEventDecision::Duplicate);
        for (std::size_t variant = 0; variant < sequenceVariants; ++variant) {
            const auto sequence = firstSequence + variant;
            if (sequence == winningSequence) continue;
            assert(recovered.Inspect("duplicate-race-peer", "partition", "consumer",
                                     EventId{88001}, sequence) ==
                   PeerEventDecision::Conflict);
        }
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
