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
        ("gplatform-peer-state-concurrency-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    const auto backupPath = journalPath.string() + ".backup";

    {
        PeerStateStore state(journalPath);

        // Many consumers may race to commit the same delivery after duplicate
        // transport notifications. The operation must remain idempotent and
        // the processed barrier and receive watermark must agree.
        constexpr std::size_t duplicateWriters = 24;
        std::atomic_size_t committed{0};
        std::vector<std::thread> workers;
        workers.reserve(duplicateWriters);
        for (std::size_t i = 0; i < duplicateWriters; ++i) {
            workers.emplace_back([&] {
                if (state.CommitProcessedAndReceived(
                        "peer-duplicate", "partition", "consumer", "topic",
                        EventId{7001}, 41)) {
                    committed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) worker.join();

        assert(committed.load(std::memory_order_relaxed) == duplicateWriters);
        assert(state.Inspect("peer-duplicate", "partition", "consumer",
                             EventId{7001}, 41) == PeerEventDecision::Duplicate);
        assert(state.LastSequence("peer-duplicate", "partition", "consumer") == 41);
        assert(state.LastReceivedSequence("peer-duplicate", "topic") == 41);

        // The same event identity cannot be committed with competing sequence
        // numbers. Exactly one racing value may establish the identity; every
        // later conflicting value must be rejected without changing either
        // durable watermark.
        constexpr std::size_t conflictingWriters = 32;
        std::atomic_size_t conflictAccepted{0};
        std::atomic_uint64_t winningSequence{0};
        workers.clear();
        workers.reserve(conflictingWriters);
        for (std::uint64_t sequence = 100; sequence < 100 + conflictingWriters; ++sequence) {
            workers.emplace_back([&, sequence] {
                if (state.CommitProcessedAndReceived(
                        "peer-conflict", "partition", "consumer", "topic",
                        EventId{9001}, sequence)) {
                    winningSequence.store(sequence, std::memory_order_relaxed);
                    conflictAccepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) worker.join();

        assert(conflictAccepted.load(std::memory_order_relaxed) == 1);
        const auto winner = winningSequence.load(std::memory_order_relaxed);
        assert(winner >= 100 && winner < 100 + conflictingWriters);
        assert(state.Inspect("peer-conflict", "partition", "consumer",
                             EventId{9001}, winner) == PeerEventDecision::Duplicate);
        assert(state.LastSequence("peer-conflict", "partition", "consumer") == winner);
        assert(state.LastReceivedSequence("peer-conflict", "topic") == winner);
        for (std::uint64_t sequence = 100; sequence < 100 + conflictingWriters; ++sequence) {
            if (sequence != winner) {
                assert(state.Inspect("peer-conflict", "partition", "consumer",
                                     EventId{9001}, sequence) == PeerEventDecision::Conflict);
            }
        }

        // Competing monotonic high-watermark updates are serialized. Regardless
        // of scheduling, the largest sequence must be the final durable value.
        constexpr std::uint64_t writers = 64;
        std::atomic_size_t accepted{0};
        workers.clear();
        workers.reserve(writers);
        for (std::uint64_t sequence = 1; sequence <= writers; ++sequence) {
            workers.emplace_back([&, sequence] {
                if (state.CommitSent("peer-watermark", "topic", sequence)) {
                    accepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) worker.join();

        assert(accepted.load(std::memory_order_relaxed) >= 1);
        assert(state.LastSentSequence("peer-watermark", "topic") == writers);

        // A stale update racing after the maximum is committed must never
        // move the watermark backwards.
        assert(!state.CommitSent("peer-watermark", "topic", writers - 1));
        assert(state.LastSentSequence("peer-watermark", "topic") == writers);

        // Independent peers and scopes must not overwrite one another while
        // writes are interleaved across threads.
        constexpr std::size_t independentPeers = 16;
        workers.clear();
        workers.reserve(independentPeers);
        for (std::size_t i = 0; i < independentPeers; ++i) {
            workers.emplace_back([&, i] {
                const auto peer = "peer-" + std::to_string(i);
                const auto partition = "partition-" + std::to_string(i);
                const auto topic = "topic-" + std::to_string(i);
                const auto sequence = static_cast<std::uint64_t>(i + 100);
                assert(state.CommitProcessedAndReceived(
                    peer, partition, "consumer", topic, EventId{i + 8000}, sequence));
                assert(state.CommitSent(peer, topic, sequence + 1));
            });
        }
        for (auto& worker : workers) worker.join();

        for (std::size_t i = 0; i < independentPeers; ++i) {
            const auto peer = "peer-" + std::to_string(i);
            const auto partition = "partition-" + std::to_string(i);
            const auto topic = "topic-" + std::to_string(i);
            const auto sequence = static_cast<std::uint64_t>(i + 100);
            assert(state.LastSequence(peer, partition, "consumer") == sequence);
            assert(state.LastReceivedSequence(peer, topic) == sequence);
            assert(state.LastSentSequence(peer, topic) == sequence + 1);
        }

        std::string error;
        assert(state.Compact(backupPath, error));
    }

    // All concurrent commits and the maximum watermark must survive replay.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.Inspect("peer-duplicate", "partition", "consumer",
                                 EventId{7001}, 41) == PeerEventDecision::Duplicate);
        assert(recovered.LastReceivedSequence("peer-duplicate", "topic") == 41);
        assert(recovered.LastSentSequence("peer-watermark", "topic") == 64);
        for (std::size_t i = 0; i < 16; ++i) {
            const auto peer = "peer-" + std::to_string(i);
            const auto partition = "partition-" + std::to_string(i);
            const auto topic = "topic-" + std::to_string(i);
            const auto sequence = static_cast<std::uint64_t>(i + 100);
            assert(recovered.LastSequence(peer, partition, "consumer") == sequence);
            assert(recovered.LastReceivedSequence(peer, topic) == sequence);
            assert(recovered.LastSentSequence(peer, topic) == sequence + 1);
        }
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
