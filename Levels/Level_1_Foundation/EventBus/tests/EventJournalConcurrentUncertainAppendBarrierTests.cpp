#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
constexpr std::size_t ContenderCount = 8;

struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-uncertain-barrier-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(const char* value) {
    std::vector<std::byte> result;
    for (const unsigned char ch : std::string(value)) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "uncertain-barrier.journal";

    std::mutex gateMutex;
    std::condition_variable gateChanged;
    bool faultInjectorEntered = false;
    bool releaseFaultInjector = false;
    std::atomic<std::size_t> contendersAttempting{0};

    {
        EventJournal journal(journalPath, [&](JournalFaultPoint point) {
            if (point != JournalFaultPoint::AfterWriteBeforeFlush) {
                return false;
            }

            std::unique_lock lock(gateMutex);
            faultInjectorEntered = true;
            gateChanged.notify_all();
            gateChanged.wait(lock, [&] { return releaseFaultInjector; });
            return true; // Deliberately report uncertain durability.
        });

        JournalAppendStatus leaderStatus = JournalAppendStatus::NotCommitted;
        std::uint64_t leaderSequence = 0xabcdu;
        std::thread leader([&] {
            leaderStatus = journal.AppendDetailed(
                "UncertainLeader", Bytes("leader-payload"), &leaderSequence);
        });

        {
            std::unique_lock lock(gateMutex);
            gateChanged.wait(lock, [&] { return faultInjectorEntered; });
        }

        std::array<JournalAppendStatus, ContenderCount> contenderStatuses{};
        std::array<std::uint64_t, ContenderCount> publishedSequences{};
        publishedSequences.fill(0xfeedu);
        std::vector<std::thread> contenders;
        contenders.reserve(ContenderCount);

        for (std::size_t index = 0; index < ContenderCount; ++index) {
            contenders.emplace_back([&, index] {
                contendersAttempting.fetch_add(1, std::memory_order_release);
                const auto payload = Bytes("contender-payload");
                contenderStatuses[index] = journal.AppendDetailed(
                    "MustRemainBlocked", payload, &publishedSequences[index]);
            });
        }

        while (contendersAttempting.load(std::memory_order_acquire) != ContenderCount) {
            std::this_thread::yield();
        }

        // Keep the leader inside the post-write fault point until every
        // contender has started its append call. Once released, the journal
        // must remain unhealthy and reject every queued append.
        {
            std::lock_guard lock(gateMutex);
            releaseFaultInjector = true;
        }
        gateChanged.notify_all();

        leader.join();
        for (auto& contender : contenders) {
            contender.join();
        }

        assert(leaderStatus == JournalAppendStatus::DurabilityUncertain);
        assert(leaderSequence == 0xabcdu);
        assert(journal.LastSequence() == 1);

        for (std::size_t index = 0; index < ContenderCount; ++index) {
            assert(contenderStatuses[index] == JournalAppendStatus::DurabilityUncertain);
            assert(publishedSequences[index] == 0xfeedu);
        }
        assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
    }

    // Reopen is the recovery boundary: the uncertain record is inspected
    // from disk, and the next successful append must continue after it.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);

        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == 1);
            assert(record.type == "UncertainLeader");
            assert(record.payload == Bytes("leader-payload"));
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 1);

        std::uint64_t nextSequence = 0;
        assert(reopened.Append("AfterReopen", Bytes("recovered"), &nextSequence));
        assert(nextSequence == 2);
        assert(reopened.LastSequence() == 2);
    }

    return 0;
}
