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
        ("gplatform-peer-state-cross-topic-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();

    constexpr std::size_t topicCount = 32;
    constexpr std::uint64_t sequence = 73;
    constexpr EventId eventId{12001};

    {
        PeerStateStore state(journalPath);
        std::atomic_size_t committed{0};
        std::vector<std::thread> workers;
        workers.reserve(topicCount);

        // A redelivered event may be associated with more than one transport
        // topic. Concurrent retries for the same processed identity and
        // sequence must remain idempotent while each topic's receive watermark
        // is durably recorded.
        for (std::size_t i = 0; i < topicCount; ++i) {
            workers.emplace_back([&, i] {
                const auto topic = "topic-" + std::to_string(i);
                if (state.CommitProcessedAndReceived(
                        "peer-cross-topic", "partition", "consumer",
                        topic, eventId, sequence)) {
                    committed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& worker : workers) {
            worker.join();
        }

        assert(committed.load(std::memory_order_relaxed) == topicCount);
        assert(state.Inspect("peer-cross-topic", "partition", "consumer",
                             eventId, sequence) == PeerEventDecision::Duplicate);
        assert(state.LastSequence("peer-cross-topic", "partition", "consumer") ==
               sequence);

        for (std::size_t i = 0; i < topicCount; ++i) {
            const auto topic = "topic-" + std::to_string(i);
            assert(state.LastReceivedSequence("peer-cross-topic", topic) == sequence);
        }
    }

    // Every per-topic receive watermark must survive journal replay, not just
    // the processed-event identity that was established by the first writer.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.Inspect("peer-cross-topic", "partition", "consumer",
                                 eventId, sequence) == PeerEventDecision::Duplicate);
        assert(recovered.LastSequence("peer-cross-topic", "partition", "consumer") ==
               sequence);

        for (std::size_t i = 0; i < topicCount; ++i) {
            const auto topic = "topic-" + std::to_string(i);
            assert(recovered.LastReceivedSequence("peer-cross-topic", topic) == sequence);
        }
        assert(recovered.RetentionMetrics("peer-cross-topic").topics == topicCount);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
