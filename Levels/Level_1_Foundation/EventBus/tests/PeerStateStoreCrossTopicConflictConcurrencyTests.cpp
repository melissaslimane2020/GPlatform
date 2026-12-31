#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <cstddef>
#include <barrier>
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
        ("gplatform-peer-state-cross-topic-conflict-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t writerCount = 48;
    constexpr std::uint64_t firstSequence = 81;
    constexpr std::uint64_t secondSequence = 82;
    constexpr EventId eventId{13001};

    std::atomic_size_t firstAccepted{0};
    std::atomic_size_t secondAccepted{0};
    std::barrier start(static_cast<std::ptrdiff_t>(writerCount));
    std::vector<std::thread> workers;
    workers.reserve(writerCount);

    {
        PeerStateStore state(journalPath);
        for (std::size_t i = 0; i < writerCount; ++i) {
            workers.emplace_back([&, i] {
                const bool first = (i % 2) == 0;
                const auto sequence = first ? firstSequence : secondSequence;
                const auto topic = "racing-topic-" + std::to_string(i);
                start.arrive_and_wait();
                const bool accepted = state.CommitProcessedAndReceived(
                    "peer-cross-topic-conflict", "partition", "consumer",
                    topic, eventId, sequence);
                if (accepted) {
                    (first ? firstAccepted : secondAccepted)
                        .fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) worker.join();

        const auto firstCount = firstAccepted.load(std::memory_order_relaxed);
        const auto secondCount = secondAccepted.load(std::memory_order_relaxed);
        // Exactly one sequence may establish an event identity, while every
        // racing topic carrying that winning sequence must be recorded.
        assert((firstCount == writerCount / 2 && secondCount == 0) ||
               (secondCount == writerCount / 2 && firstCount == 0));

        const auto winner = firstCount != 0 ? firstSequence : secondSequence;
        assert(state.Inspect("peer-cross-topic-conflict", "partition", "consumer",
                             eventId, winner) == PeerEventDecision::Duplicate);
        assert(state.LastSequence("peer-cross-topic-conflict", "partition", "consumer") ==
               winner);
        for (std::size_t i = 0; i < writerCount; ++i) {
            const auto topic = "racing-topic-" + std::to_string(i);
            const bool topicWon = ((i % 2) == 0) == (winner == firstSequence);
            assert(state.LastReceivedSequence("peer-cross-topic-conflict", topic) ==
                   (topicWon ? winner : 0));
        }
        assert(state.RetentionMetrics("peer-cross-topic-conflict").topics ==
               writerCount / 2);
    }

    // Verify the event identity and only the winning topics survive replay.
    {
        PeerStateStore recovered(journalPath);
        const auto winner = firstAccepted.load(std::memory_order_relaxed) != 0
            ? firstSequence : secondSequence;
        assert(recovered.Inspect("peer-cross-topic-conflict", "partition", "consumer",
                                 eventId, winner) == PeerEventDecision::Duplicate);
        for (std::size_t i = 0; i < writerCount; ++i) {
            const auto topic = "racing-topic-" + std::to_string(i);
            const bool topicWon = ((i % 2) == 0) == (winner == firstSequence);
            assert(recovered.LastReceivedSequence("peer-cross-topic-conflict", topic) ==
                   (topicWon ? winner : 0));
        }
        assert(recovered.RetentionMetrics("peer-cross-topic-conflict").topics ==
               writerCount / 2);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
