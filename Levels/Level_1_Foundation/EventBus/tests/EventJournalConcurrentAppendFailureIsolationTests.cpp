#include <GPlatform/Events/EventJournal.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
constexpr std::size_t WriterCount = 8;
constexpr std::size_t AttemptsPerWriter = 40;

struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-failure-isolation-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Payload(std::size_t writer, std::size_t attempt) {
    const auto text = std::to_string(writer) + ":" + std::to_string(attempt);
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "failure-isolation.journal";

    // Fail every fifth append before any bytes are written. The injector runs
    // under the journal's append mutex, while callers race from independent
    // threads; rejected attempts must not consume sequence numbers.
    std::atomic<std::size_t> injectorCalls{0};
    EventJournal journal(journalPath, [&](JournalFaultPoint point) {
        if (point != JournalFaultPoint::BeforeWrite) {
            return false;
        }
        const auto call = injectorCalls.fetch_add(1, std::memory_order_relaxed) + 1;
        return call % 5 == 0;
    });

    std::array<std::vector<std::uint64_t>, WriterCount> committedSequences;
    std::array<std::size_t, WriterCount> rejectedAttempts{};
    std::atomic<bool> unexpectedStatus{false};
    std::vector<std::thread> writers;
    writers.reserve(WriterCount);

    for (std::size_t writer = 0; writer < WriterCount; ++writer) {
        writers.emplace_back([&, writer] {
            auto& sequences = committedSequences[writer];
            sequences.reserve(AttemptsPerWriter);

            for (std::size_t attempt = 0; attempt < AttemptsPerWriter; ++attempt) {
                std::uint64_t publishedSequence = 0xfeedu;
                const auto payload = Payload(writer, attempt);
                const auto status = journal.AppendDetailed(
                    "ConcurrentFailureIsolation", payload, &publishedSequence);

                if (status == JournalAppendStatus::NotCommitted) {
                    ++rejectedAttempts[writer];
                    if (publishedSequence != 0xfeedu) {
                        unexpectedStatus.store(true, std::memory_order_release);
                    }
                    continue;
                }

                if (status != JournalAppendStatus::Committed || publishedSequence == 0) {
                    unexpectedStatus.store(true, std::memory_order_release);
                    continue;
                }
                sequences.push_back(publishedSequence);
            }
        });
    }

    for (auto& writer : writers) {
        writer.join();
    }

    assert(!unexpectedStatus.load(std::memory_order_acquire));
    assert(injectorCalls.load(std::memory_order_relaxed) == WriterCount * AttemptsPerWriter);

    std::vector<std::uint64_t> allCommitted;
    std::size_t rejected = 0;
    for (std::size_t writer = 0; writer < WriterCount; ++writer) {
        rejected += rejectedAttempts[writer];
        allCommitted.insert(allCommitted.end(),
            committedSequences[writer].begin(), committedSequences[writer].end());
        assert(std::is_sorted(committedSequences[writer].begin(),
            committedSequences[writer].end()));
    }

    // Exactly one in five attempts is rejected, independent of which writer
    // happened to acquire the journal lock for that attempt.
    const auto totalAttempts = WriterCount * AttemptsPerWriter;
    assert(rejected == totalAttempts / 5);
    assert(allCommitted.size() == totalAttempts - rejected);
    std::sort(allCommitted.begin(), allCommitted.end());
    for (std::size_t index = 0; index < allCommitted.size(); ++index) {
        assert(allCommitted[index] == index + 1);
    }
    assert(journal.LastSequence() == allCommitted.size());

    // Reopening and replaying proves the successful sequence space is
    // durable and that rejected writes left no partial records behind.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == allCommitted.size());

        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == replayed);
            assert(record.type == "ConcurrentFailureIsolation");
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == allCommitted.size());
    }

    return 0;
}
