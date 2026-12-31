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

using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-received-idempotency-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t writerCount = 64;
    constexpr std::uint64_t committedSequence = 913;

    {
        PeerStateStore state(journalPath);
        std::barrier start(static_cast<std::ptrdiff_t>(writerCount));
        std::atomic_size_t accepted{0};
        std::vector<std::thread> workers;
        workers.reserve(writerCount);

        // A duplicated transport ACK may be delivered to many workers at once.
        // Every equal-sequence retry must be idempotently accepted, while the
        // journal and in-memory watermark must represent one durable value.
        for (std::size_t i = 0; i < writerCount; ++i) {
            workers.emplace_back([&] {
                start.arrive_and_wait();
                if (state.CommitReceived("peer-ack-race", "events",
                                         committedSequence)) {
                    accepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& worker : workers) {
            worker.join();
        }

        assert(accepted.load(std::memory_order_relaxed) == writerCount);
        assert(state.LastReceivedSequence("peer-ack-race", "events") ==
               committedSequence);
        assert(state.PeerCount() == 1);
        const auto metrics = state.RetentionMetrics("peer-ack-race");
        assert(metrics.topics == 1);
        assert(metrics.processedScopes == 0);
        assert(metrics.eventIdentities == 0);

        // A stale ACK must not weaken the watermark after the concurrent race.
        assert(!state.CommitReceived("peer-ack-race", "events",
                                     committedSequence - 1));
        assert(state.LastReceivedSequence("peer-ack-race", "events") ==
               committedSequence);
    }

    // Replaying the journal must retain the same watermark and idempotency.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.PeerCount() == 1);
        assert(recovered.LastReceivedSequence("peer-ack-race", "events") ==
               committedSequence);
        assert(recovered.CommitReceived("peer-ack-race", "events",
                                        committedSequence));
        assert(!recovered.CommitReceived("peer-ack-race", "events",
                                         committedSequence - 1));
        assert(recovered.LastReceivedSequence("peer-ack-race", "events") ==
               committedSequence);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
