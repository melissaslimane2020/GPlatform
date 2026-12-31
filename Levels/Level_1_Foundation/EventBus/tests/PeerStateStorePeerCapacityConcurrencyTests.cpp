#include <GPlatform/Events/Distributed/PeerStateStore.hpp>

#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path UniqueJournalPath() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        ("gplatform-peer-state-peer-capacity-race-" + std::to_string(stamp) + ".journal");
}
}

int main() {
    const auto journalPath = UniqueJournalPath();
    auto backupPath = journalPath;
    backupPath += ".backup";
    auto lockPath = journalPath;
    lockPath += ".lock";

    {
        PeerStateStore state(journalPath);

        // Leave exactly one global peer slot. The final slot is deliberately
        // contested by writers entering through different state categories.
        for (std::size_t i = 0; i + 1 < PeerStateStore::MaxPeers; ++i) {
            const auto peer = "race-seed-" + std::to_string(i);
            assert(state.CommitSent(peer, "seed-topic", 1));
        }
        assert(state.PeerCount() == PeerStateStore::MaxPeers - 1);

        constexpr std::size_t contenders = 32;
        std::atomic_size_t accepted{0};
        std::atomic_size_t sentAccepted{0};
        std::atomic_size_t receivedAccepted{0};
        std::atomic_size_t processedAccepted{0};
        std::vector<std::thread> workers;
        workers.reserve(contenders);

        for (std::size_t i = 0; i < contenders; ++i) {
            workers.emplace_back([&, i] {
                const auto peer = "race-contender-" + std::to_string(i);
                bool committed = false;
                switch (i % 3) {
                case 0:
                    committed = state.CommitSent(peer, "topic", 1);
                    if (committed) sentAccepted.fetch_add(1, std::memory_order_relaxed);
                    break;
                case 1:
                    committed = state.CommitReceived(peer, "topic", 1);
                    if (committed) receivedAccepted.fetch_add(1, std::memory_order_relaxed);
                    break;
                default:
                    committed = state.CommitProcessed(
                        peer, "partition", "consumer",
                        GPlatform::Events::EventId{static_cast<std::uint64_t>(i + 1)}, 1);
                    if (committed) processedAccepted.fetch_add(1, std::memory_order_relaxed);
                    break;
                }
                if (committed) accepted.fetch_add(1, std::memory_order_relaxed);
            });
        }
        for (auto& worker : workers) worker.join();

        assert(accepted.load(std::memory_order_relaxed) == 1);
        assert(sentAccepted.load(std::memory_order_relaxed) +
                   receivedAccepted.load(std::memory_order_relaxed) +
                   processedAccepted.load(std::memory_order_relaxed) == 1);
        assert(state.PeerCount() == PeerStateStore::MaxPeers);

        // The losing peers must remain absent, and a winner's existing state
        // must still be writable without consuming another peer slot.
        std::size_t presentContenders = 0;
        for (std::size_t i = 0; i < contenders; ++i) {
            if (state.ContainsPeer("race-contender-" + std::to_string(i)))
                ++presentContenders;
        }
        assert(presentContenders == 1);
        assert(!state.CommitSent("peer-after-capacity", "topic", 1));
        assert(!state.CommitReceived("peer-after-capacity", "topic", 1));
        assert(!state.CommitProcessed("peer-after-capacity", "partition", "consumer",
                                      GPlatform::Events::EventId{99999}, 1));
    }

    // Replay must preserve the single winner and the global capacity barrier.
    {
        PeerStateStore recovered(journalPath);
        assert(recovered.PeerCount() == PeerStateStore::MaxPeers);
        std::size_t presentContenders = 0;
        for (std::size_t i = 0; i < 32; ++i) {
            if (recovered.ContainsPeer("race-contender-" + std::to_string(i)))
                ++presentContenders;
        }
        assert(presentContenders == 1);
        assert(!recovered.ContainsPeer("peer-after-capacity"));
        assert(!recovered.CommitSent("peer-after-restart", "topic", 1));
        assert(recovered.PeerCount() == PeerStateStore::MaxPeers);
    }

    std::error_code ignored;
    std::filesystem::remove(backupPath, ignored);
    std::filesystem::remove(journalPath, ignored);
    std::filesystem::remove(lockPath, ignored);
    return 0;
}
