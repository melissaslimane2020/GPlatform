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
        ("gplatform-peer-state-received-watermark-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    constexpr std::size_t writerCount = 64;
    constexpr std::uint64_t maximumSequence = writerCount;

    {
        PeerStateStore state(journalPath);
        std::atomic_size_t accepted{0};
        std::barrier start(static_cast<std::ptrdiff_t>(writerCount));
        std::vector<std::thread> workers;
        workers.reserve(writerCount);

        // Concurrent transport receive acknowledgements must never move the
        // durable per-peer/topic receive watermark backwards.
        for (std::uint64_t sequence = 1; sequence <= maximumSequence; ++sequence) {
            workers.emplace_back([&, sequence] {
                start.arrive_and_wait();
                if (state.CommitReceived("peer-received-race", "events", sequence)) {
                    accepted.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& worker : workers) {
            worker.join();
        }

        assert(accepted.load(std::memory_order_relaxed) >= 1);
        assert(state.LastReceivedSequence("peer-received-race", "events") ==
               maximumSequence);

        // Repeating the current watermark is idempotent; an older value is
        // rejected and cannot weaken the replay barrier.
        assert(state.CommitReceived("peer-received-race", "events", maximumSequence));
        assert(!state.CommitReceived("peer-received-race", "events",
                                     maximumSequence - 1));
        assert(state.LastReceivedSequence("peer-received-race", "events") ==
               maximumSequence);
        assert(state.RetentionMetrics("peer-received-race").topics == 1);
    }

    // The winning high-watermark must remain monotonic after journal replay.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.LastReceivedSequence("peer-received-race", "events") ==
               maximumSequence);
        assert(recovered.CommitReceived("peer-received-race", "events",
                                        maximumSequence));
        assert(!recovered.CommitReceived("peer-received-race", "events",
                                         maximumSequence - 1));
        assert(recovered.LastReceivedSequence("peer-received-race", "events") ==
               maximumSequence);
    }

    std::error_code ignored;
    std::filesystem::remove(journalPath, ignored);
    auto lockPath = journalPath;
    lockPath += ".lock";
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
