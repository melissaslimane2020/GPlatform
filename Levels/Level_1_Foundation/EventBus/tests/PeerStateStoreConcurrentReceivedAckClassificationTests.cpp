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

using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-received-ack-classification-" +
         std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::uint64_t committedSequence = 700;
    constexpr std::uint64_t staleSequence = committedSequence - 1;
    constexpr std::size_t duplicateWriters = 48;
    constexpr std::size_t staleWriters = 48;
    constexpr std::size_t writerCount = duplicateWriters + staleWriters;

    {
        PeerStateStore state(journalPath);
        assert(state.CommitReceived("peer-ack-classification", "events",
                                    committedSequence));

        std::barrier start(static_cast<std::ptrdiff_t>(writerCount));
        std::atomic_size_t duplicateAccepted{0};
        std::atomic_size_t staleAccepted{0};
        std::vector<std::thread> workers;
        workers.reserve(writerCount);

        // Equal ACK retransmissions and delayed stale ACKs arrive together.
        // Equal values must remain idempotently accepted while stale values
        // must never roll the durable receive watermark backwards.
        for (std::size_t i = 0; i < duplicateWriters; ++i) {
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitReceived("peer-ack-classification", "events",
                                         committedSequence)) {
                    duplicateAccepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (std::size_t i = 0; i < staleWriters; ++i) {
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitReceived("peer-ack-classification", "events",
                                         staleSequence)) {
                    staleAccepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& worker : workers) {
            worker.join();
        }

        assert(duplicateAccepted.load(std::memory_order_relaxed) ==
               duplicateWriters);
        assert(staleAccepted.load(std::memory_order_relaxed) == 0);
        assert(state.LastReceivedSequence("peer-ack-classification", "events") ==
               committedSequence);
        assert(state.PeerCount() == 1);

        const auto metrics = state.RetentionMetrics("peer-ack-classification");
        assert(metrics.topics == 1);
        assert(metrics.processedScopes == 0);
        assert(metrics.eventIdentities == 0);
    }

    // The concurrent classification must survive journal replay unchanged.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.LastReceivedSequence("peer-ack-classification", "events") ==
               committedSequence);
        assert(recovered.CommitReceived("peer-ack-classification", "events",
                                        committedSequence));
        assert(!recovered.CommitReceived("peer-ack-classification", "events",
                                         staleSequence));
        assert(recovered.LastReceivedSequence("peer-ack-classification", "events") ==
               committedSequence);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
