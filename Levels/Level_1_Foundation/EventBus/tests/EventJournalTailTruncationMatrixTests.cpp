#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <cstddef>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-tail-matrix-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(std::string_view value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::vector<char> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    std::vector<char> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(value);
    }
    assert(input.eof());
    return result;
}
}

int main() {
    TemporaryDirectory temporary;
    const auto fixture = temporary.path / "complete.journal";
    constexpr std::string_view firstType = "Stable";
    constexpr std::string_view firstPayload = "base";
    constexpr std::string_view tailType = "Tail";
    const auto tailPayload = std::string(96, 'x');

    {
        EventJournal journal(fixture);
        assert(journal.Append(std::string(firstType), Bytes(firstPayload)));
        assert(journal.Append(std::string(tailType), Bytes(tailPayload)));
        assert(journal.LastSequence() == 2);
    }

    constexpr std::uintmax_t headerBytes = 24;
    const auto firstRecordBytes =
        headerBytes + firstType.size() + firstPayload.size();
    const auto original = ReadBytes(fixture);
    const auto originalBytes = static_cast<std::uintmax_t>(original.size());
    const auto secondRecordBytes = originalBytes - firstRecordBytes;
    assert(secondRecordBytes == headerBytes + tailType.size() + tailPayload.size());

    std::size_t repairedCases = 0;
    // Exercise every non-empty truncation point, including cuts inside the
    // first record where recovery must retain an empty valid prefix.
    for (std::uintmax_t cutBytes = 1; cutBytes < originalBytes; ++cutBytes) {
        // A cut exactly between records is a valid journal, not a torn tail.
        if (cutBytes == firstRecordBytes) {
            continue;
        }

        const auto journalPath = temporary.path /
            ("cut-" + std::to_string(cutBytes) + ".journal");
        assert(std::filesystem::copy_file(
            fixture, journalPath, std::filesystem::copy_options::none));
        std::filesystem::resize_file(journalPath, cutBytes);

        const bool firstRecordComplete = cutBytes > firstRecordBytes;
        const std::uint64_t expectedValidSequence = firstRecordComplete ? 1 : 0;
        const std::uintmax_t expectedRecoveredBytes =
            firstRecordComplete ? firstRecordBytes : 0;

        std::filesystem::path backupPath;
        {
            EventJournal recovered(journalPath);
            const auto report = recovered.LastRecoveryReport();
            assert(report.repaired);
            assert(report.originalBytes == cutBytes);
            assert(report.lastValidSequence == expectedValidSequence);
            assert(report.recoveredBytes == expectedRecoveredBytes);
            assert(!report.backupPath.empty());
            assert(std::filesystem::exists(report.backupPath));
            assert(std::filesystem::file_size(report.backupPath) == cutBytes);
            assert(ReadBytes(report.backupPath) ==
                std::vector<char>(original.begin(), original.begin() +
                    static_cast<std::ptrdiff_t>(cutBytes)));
            assert(std::filesystem::file_size(journalPath) == expectedRecoveredBytes);
            assert(recovered.LastSequence() == expectedValidSequence);

            std::string error;
            std::size_t records = 0;
            assert(recovered.Replay([&](const JournalRecord& record) {
                ++records;
                assert(firstRecordComplete);
                assert(record.sequence == 1);
                assert(record.type == firstType);
                assert(record.payload == Bytes(firstPayload));
                return true;
            }, error));
            assert(error.empty());
            assert(records == (firstRecordComplete ? 1u : 0u));

            std::uint64_t appendedSequence = 0;
            assert(recovered.Append("AfterRepair", Bytes("next"), &appendedSequence));
            assert(appendedSequence == expectedValidSequence + 1);
            assert(recovered.LastSequence() == expectedValidSequence + 1);
            backupPath = report.backupPath;
        }

        {
            EventJournal reopened(journalPath);
            assert(reopened.LastSequence() == expectedValidSequence + 1);
            std::string error;
            std::size_t records = 0;
            assert(reopened.Replay([&](const JournalRecord& record) {
                ++records;
                if (firstRecordComplete && records == 1) {
                    assert(record.sequence == 1);
                    assert(record.type == firstType);
                    assert(record.payload == Bytes(firstPayload));
                } else {
                    assert(record.sequence == expectedValidSequence + 1);
                    assert(record.type == "AfterRepair");
                    assert(record.payload == Bytes("next"));
                }
                return true;
            }, error));
            assert(error.empty());
            assert(records == expectedValidSequence + 1);
        }

        // The recovery operation must never rewrite or truncate its evidence.
        assert(ReadBytes(backupPath) ==
            std::vector<char>(original.begin(), original.begin() +
                static_cast<std::ptrdiff_t>(cutBytes)));
        std::error_code ignored;
        std::filesystem::remove(backupPath, ignored);
        ++repairedCases;
    }

    assert(repairedCases == originalBytes - 2);
    return 0;
}
