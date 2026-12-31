#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <barrier>
#include <cassert>
#include <chrono>
#include <cstddef>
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
        ("gplatform-peer-state-forget-commit-race-" + std::to_string(stamp) + ".journal");
}

struct Snapshot {
    bool contains = false;
    std::uint64_t processed = 0;
    std::uint64_t sent = 0;
    std::uint64_t received = 0;
    PeerStateRetentionMetrics metrics{};
    std::size_t peerCount = 0;
};

Snapshot ReadSnapshot(const PeerStateStore& state) {
    Snapshot value;
    value.contains = state.ContainsPeer("peer-race");
    value.processed = state.LastSequence("peer-race", "partition", "consumer");
    value.sent = state.LastSentSequence("peer-race", "topic");
    value.received = state.LastReceivedSequence("peer-race", "topic");
    value.metrics = state.RetentionMetrics("peer-race");
    value.peerCount = state.PeerCount();
    return value;
}

void AssertSame(const Snapshot& left, const Snapshot& right) {
    assert(left.contains == right.contains);
    assert(left.processed == right.processed);
    assert(left.sent == right.sent);
    assert(left.received == right.received);
    assert(left.metrics.processedScopes == right.metrics.processedScopes);
    assert(left.metrics.topics == right.metrics.topics);
    assert(left.metrics.eventIdentities == right.metrics.eventIdentities);
    assert(left.metrics.retainedBytes == right.metrics.retainedBytes);
    assert(left.peerCount == right.peerCount);
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t rounds = 24;
    constexpr std::size_t workersPerRound = 4;

    Snapshot beforeReplay;
    {
        PeerStateStore state(journalPath);
        // Repeatedly race all durable mutation classes against ForgetPeer.
        // The store mutex must serialize each complete journal/state transition:
        // no torn processed/received pair, stale in-memory record, or lost replay
        // barrier may appear regardless of which operation wins the race.
        for (std::size_t round = 0; round < rounds; ++round) {
            std::barrier start(static_cast<std::ptrdiff_t>(workersPerRound));
            std::atomic_size_t successful{0};
            std::vector<std::thread> workers;
            workers.reserve(workersPerRound);

            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitProcessedAndReceived(
                        "peer-race", "partition", "consumer", "topic",
                        EventId{51001}, 71)) {
                    successful.fetch_add(1, std::memory_order_relaxed);
                }
            });
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitSent("peer-race", "topic", 83)) {
                    successful.fetch_add(1, std::memory_order_relaxed);
                }
            });
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitReceived("peer-race", "topic", 89)) {
                    successful.fetch_add(1, std::memory_order_relaxed);
                }
            });
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.ForgetPeer("peer-race")) {
                    successful.fetch_add(1, std::memory_order_relaxed);
                }
            });

            for (auto& worker : workers) {
                worker.join();
            }
            assert(successful.load(std::memory_order_relaxed) == workersPerRound);

            // Keep a control peer active while the target peer is repeatedly
            // forgotten and re-enrolled; its durable state must remain isolated.
            assert(state.CommitSent("peer-control", "control-topic", round + 1));
            assert(state.LastSentSequence("peer-control", "control-topic") == round + 1);
        }

        beforeReplay = ReadSnapshot(state);
        assert(state.LastSentSequence("peer-control", "control-topic") == rounds);
    }

    // Reopening replays the exact interleaving recorded by the journal. The
    // recovered state and retention accounting must match the live state.
    {
        PeerStateStore recovered(journalPath);
        AssertSame(beforeReplay, ReadSnapshot(recovered));
        assert(recovered.LastSentSequence("peer-control", "control-topic") == rounds);

        // A fresh durable mutation after replay must remain valid and visible.
        assert(recovered.CommitSent("peer-race", "post-replay", 97));
        assert(recovered.LastSentSequence("peer-race", "post-replay") == 97);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
