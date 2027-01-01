#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-rewrite-validation-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::vector<std::byte> Bytes(const std::string& value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::vector<char> ReadFile(const std::filesystem::path& path) {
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
    const auto journalPath = temporary.path / "rewrite-validation.journal";
    const auto baselinePayload = Bytes("known-good");

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", baselinePayload));
        assert(journal.LastSequence() == 1);
        const auto baselineBytes = ReadFile(journalPath);
        assert(!baselineBytes.empty());

        // Rewrite must reject a payload that cannot be represented within
        // the journal's declared per-record limit, without replacing the
        // active file or changing the live sequence watermark.
        std::vector<JournalRecord> oversizedSnapshot;
        oversizedSnapshot.emplace_back(
            0,
            "Oversized",
            std::vector<std::byte>(
                static_cast<std::size_t>(EventJournal::MaxRecordPayloadBytes) + 1,
                std::byte{0xA5}));

        std::string error;
        assert(!journal.Rewrite(oversizedSnapshot, error));
        assert(!error.empty());
        assert(journal.LastSequence() == 1);
        assert(ReadFile(journalPath) == baselineBytes);

        // The journal remains usable after rejecting invalid maintenance
        // input; the next committed record must follow the baseline.
        assert(journal.Append("AfterRejectedRewrite", Bytes("still-healthy")));
        assert(journal.LastSequence() == 2);
    }

    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            if (visited == 1) {
                assert(record.sequence == 1);
                assert(record.type == "Baseline");
                assert(record.payload == baselinePayload);
            } else {
                assert(record.sequence == 2);
                assert(record.type == "AfterRejectedRewrite");
                assert(record.payload == Bytes("still-healthy"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }

    return 0;
}
