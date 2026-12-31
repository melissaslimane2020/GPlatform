#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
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
        ("gplatform-peer-state-concurrent-compaction-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    const auto backupPath = journalPath.string() + ".backup";
    constexpr std::size_t writerCount = 64;

    {
        PeerStateStore state(journalPath);
        assert(state.CommitProcessedAndReceived(
            "seed-peer", "seed-partition", "consumer", "seed-topic",
            EventId{50000}, 1));

        std::atomic_size_t committed{0};
        std::atomic<bool> compactionSucceeded{false};
        std::atomic<bool> compactionFinished{false};

        // The compactor races with independent durable appends. Each peer has
        // its own scope so scheduling cannot turn a valid append into a stale
        // sequence rejection.
        std::thread compactor([&] {
            std::string error;
            compactionSucceeded.store(state.Compact(backupPath, error),
                                      std::memory_order_release);
            compactionFinished.store(true, std::memory_order_release);
        });

        std::vector<std::thread> workers;
        workers.reserve(writerCount);
        for (std::size_t i = 0; i < writerCount; ++i) {
            workers.emplace_back([&, i] {
                const auto peer = "compact-peer-" + std::to_string(i);
                const auto partition = "partition-" + std::to_string(i);
                const auto topic = "topic-" + std::to_string(i);
                const auto sequence = static_cast<std::uint64_t>(i + 10);
                if (state.CommitProcessedAndReceived(
                        peer, partition, "consumer", topic,
                        EventId{50001 + i}, sequence)) {
                    committed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& worker : workers) worker.join();
        compactor.join();

        assert(compactionFinished.load(std::memory_order_acquire));
        assert(compactionSucceeded.load(std::memory_order_acquire));
        assert(committed.load(std::memory_order_relaxed) == writerCount);
        assert(state.Inspect("seed-peer", "seed-partition", "consumer",
                             EventId{50000}, 1) == PeerEventDecision::Duplicate);
        for (std::size_t i = 0; i < writerCount; ++i) {
            const auto peer = "compact-peer-" + std::to_string(i);
            const auto partition = "partition-" + std::to_string(i);
            const auto topic = "topic-" + std::to_string(i);
            const auto sequence = static_cast<std::uint64_t>(i + 10);
            assert(state.Inspect(peer, partition, "consumer",
                                 EventId{50001 + i}, sequence) == PeerEventDecision::Duplicate);
            assert(state.LastReceivedSequence(peer, topic) == sequence);
        }
    }

    // A compaction concurrent with appends must leave a replayable journal
    // containing both sides of the race, not merely the pre-compaction snapshot.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.Inspect("seed-peer", "seed-partition", "consumer",
                                 EventId{50000}, 1) == PeerEventDecision::Duplicate);
        for (std::size_t i = 0; i < writerCount; ++i) {
            const auto peer = "compact-peer-" + std::to_string(i);
            const auto partition = "partition-" + std::to_string(i);
            const auto topic = "topic-" + std::to_string(i);
            const auto sequence = static_cast<std::uint64_t>(i + 10);
            assert(recovered.Inspect(peer, partition, "consumer",
                                     EventId{50001 + i}, sequence) == PeerEventDecision::Duplicate);
            assert(recovered.LastReceivedSequence(peer, topic) == sequence);
        }
        assert(recovered.PeerCount() == writerCount + 1);
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
