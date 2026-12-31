#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <cstddef>
#include <chrono>
#include <filesystem>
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
    const auto originalBytes = std::filesystem::file_size(fixture);
    const auto secondRecordBytes = originalBytes - firstRecordBytes;
    assert(secondRecordBytes == headerBytes + tailType.size() + tailPayload.size());

    std::size_t repairedCases = 0;
    for (std::uintmax_t cutBytes = firstRecordBytes + 1;
         cutBytes < originalBytes;
         ++cutBytes) {
        const auto journalPath = temporary.path /
            ("cut-" + std::to_string(cutBytes) + ".journal");
        assert(std::filesystem::copy_file(
            fixture, journalPath, std::filesystem::copy_options::none));
        std::filesystem::resize_file(journalPath, cutBytes);

        std::filesystem::path backupPath;
        {
            EventJournal recovered(journalPath);
            const auto report = recovered.LastRecoveryReport();
            assert(report.repaired);
            assert(report.originalBytes == cutBytes);
            assert(report.lastValidSequence == 1);
            assert(report.recoveredBytes == firstRecordBytes);
            assert(!report.backupPath.empty());
            assert(std::filesystem::exists(report.backupPath));
            assert(std::filesystem::file_size(report.backupPath) == cutBytes);
            assert(std::filesystem::file_size(journalPath) == firstRecordBytes);
            assert(recovered.LastSequence() == 1);

            std::string error;
            std::size_t records = 0;
            assert(recovered.Replay([&](const JournalRecord& record) {
                ++records;
                assert(record.sequence == 1);
                assert(record.type == firstType);
                assert(record.payload == Bytes(firstPayload));
                return true;
            }, error));
            assert(error.empty());
            assert(records == 1);

            assert(recovered.Append("AfterRepair", Bytes("next")));
            assert(recovered.LastSequence() == 2);
            backupPath = report.backupPath;
        }

        {
            EventJournal reopened(journalPath);
            assert(reopened.LastSequence() == 2);
            std::string error;
            std::size_t records = 0;
            assert(reopened.Replay([&](const JournalRecord&) {
                ++records;
                return true;
            }, error));
            assert(error.empty());
            assert(records == 2);
        }

        std::error_code ignored;
        std::filesystem::remove(backupPath, ignored);
        ++repairedCases;
    }

    assert(repairedCases == secondRecordBytes - 1);
    return 0;
}
