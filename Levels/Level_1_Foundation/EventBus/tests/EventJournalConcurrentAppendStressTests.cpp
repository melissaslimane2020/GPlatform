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
#include <string_view>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
constexpr std::size_t WriterCount = 8;
constexpr std::size_t RecordsPerWriter = 32;
constexpr std::size_t ExpectedRecords = WriterCount * RecordsPerWriter;

struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-concurrent-append-stress-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Encode(std::size_t writer, std::size_t ordinal) {
    const auto value = std::to_string(writer) + ":" + std::to_string(ordinal);
    std::vector<std::byte> bytes;
    bytes.reserve(value.size());
    for (const unsigned char ch : value) {
        bytes.push_back(static_cast<std::byte>(ch));
    }
    return bytes;
}

bool Decode(const std::vector<std::byte>& bytes, std::size_t& writer, std::size_t& ordinal) {
    std::string value;
    value.reserve(bytes.size());
    for (const auto byte : bytes) {
        value.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }

    const auto separator = value.find(':');
    if (separator == std::string::npos || separator == 0 || separator + 1 >= value.size()) {
        return false;
    }

    try {
        std::size_t writerConsumed = 0;
        std::size_t ordinalConsumed = 0;
        writer = std::stoull(value.substr(0, separator), &writerConsumed);
        ordinal = std::stoull(value.substr(separator + 1), &ordinalConsumed);
        return writerConsumed == separator &&
            ordinalConsumed == value.size() - separator - 1;
    } catch (...) {
        return false;
    }
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "concurrent-append-stress.journal";

    std::array<std::vector<std::uint64_t>, WriterCount> writerSequences;
    std::atomic<std::size_t> successfulAppends{0};
    std::atomic<bool> appendFailure{false};
    std::vector<std::thread> writers;
    writers.reserve(WriterCount);

    {
        EventJournal journal(journalPath);

        for (std::size_t writer = 0; writer < WriterCount; ++writer) {
            writers.emplace_back([&, writer] {
                auto& sequences = writerSequences[writer];
                sequences.reserve(RecordsPerWriter);

                for (std::size_t ordinal = 0; ordinal < RecordsPerWriter; ++ordinal) {
                    std::uint64_t sequence = 0;
                    const auto payload = Encode(writer, ordinal);
                    if (!journal.Append("ConcurrentStress", payload, &sequence)) {
                        appendFailure.store(true, std::memory_order_release);
                        return;
                    }
                    if (sequence == 0) {
                        appendFailure.store(true, std::memory_order_release);
                        return;
                    }
                    sequences.push_back(sequence);
                    successfulAppends.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& writer : writers) {
            writer.join();
        }
        writers.clear();

        assert(!appendFailure.load(std::memory_order_acquire));
        assert(successfulAppends.load(std::memory_order_relaxed) == ExpectedRecords);
        assert(journal.LastSequence() == ExpectedRecords);

        // Each writer submits records serially. Interleaving between writers
        // is unrestricted, but a writer's own committed sequence must rise.
        for (const auto& sequences : writerSequences) {
            assert(sequences.size() == RecordsPerWriter);
            assert(std::is_sorted(sequences.begin(), sequences.end()));
            assert(std::adjacent_find(sequences.begin(), sequences.end()) == sequences.end());
            assert(sequences.front() > 0);
        }
    }

    // Reopen the journal to verify that the concurrent workload was persisted,
    // not merely visible in the original in-memory instance.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == ExpectedRecords);

        std::array<std::vector<bool>, WriterCount> observed;
        for (auto& writer : observed) {
            writer.assign(RecordsPerWriter, false);
        }

        std::size_t replayed = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == replayed);
            assert(record.type == "ConcurrentStress");

            std::size_t writer = 0;
            std::size_t ordinal = 0;
            assert(Decode(record.payload, writer, ordinal));
            assert(writer < WriterCount);
            assert(ordinal < RecordsPerWriter);
            assert(!observed[writer][ordinal]);
            observed[writer][ordinal] = true;
            return true;
        }, error));

        assert(error.empty());
        assert(replayed == ExpectedRecords);
        for (const auto& writer : observed) {
            assert(std::all_of(writer.begin(), writer.end(), [](bool present) {
                return present;
            }));
        }

        // The sequence numbers returned to each writer must identify the
        // exact records that were replayed, despite arbitrary cross-writer
        // interleaving.
        std::array<std::vector<std::size_t>, WriterCount> replayedOrdinals;
        for (auto& writer : replayedOrdinals) {
            writer.reserve(RecordsPerWriter);
        }

        std::array<std::vector<std::uint64_t>, WriterCount> replayedSequences;
        std::size_t secondPassCount = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++secondPassCount;
            std::size_t writer = 0;
            std::size_t ordinal = 0;
            assert(Decode(record.payload, writer, ordinal));
            replayedOrdinals[writer].push_back(ordinal);
            replayedSequences[writer].push_back(record.sequence);
            return true;
        }, error));
        assert(error.empty());
        assert(secondPassCount == ExpectedRecords);

        for (std::size_t writer = 0; writer < WriterCount; ++writer) {
            assert(replayedOrdinals[writer].size() == RecordsPerWriter);
            assert(replayedSequences[writer] == writerSequences[writer]);
            for (std::size_t ordinal = 0; ordinal < RecordsPerWriter; ++ordinal) {
                assert(replayedOrdinals[writer][ordinal] == ordinal);
            }
        }
    }

    return 0;
}
