#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-rewrite-validation-isolation-" + std::to_string(stamp));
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

std::vector<std::byte> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());

    std::vector<std::byte> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    }
    assert(input.eof());
    return result;
}

void AssertNoRewriteStagingFiles(const std::filesystem::path& directory) {
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto filename = entry.path().filename().string();
        assert(filename.find(".rewrite.") == std::string::npos);
    }
}

void AssertBaseline(EventJournal& journal,
                    const std::vector<std::byte>& originalBytes) {
    assert(ReadBytes(journal.Path()) == originalBytes);
    assert(journal.LastSequence() == 1);

    std::string error = "stale error";
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "Baseline");
        assert(record.payload == Bytes("preserve-me"));
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 1);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "active.journal";
    const auto baselinePayload = Bytes("preserve-me");
    std::vector<std::byte> originalBytes;

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Baseline", baselinePayload));
        assert(journal.LastSequence() == 1);
        originalBytes = ReadBytes(journalPath);
        assert(!originalBytes.empty());

        // Put a valid staged record before each invalid record. Rewrite must
        // reject the complete snapshot without publishing a partial history.
        const std::vector<JournalRecord> emptyTypeSnapshot{
            JournalRecord{500, "WouldBeStaged", Bytes("temporary")},
            JournalRecord{900, "", Bytes("invalid-empty-type")}
        };

        std::string error = "stale error";
        assert(!journal.Rewrite(emptyTypeSnapshot, error));
        assert(!error.empty());
        AssertBaseline(journal, originalBytes);
        AssertNoRewriteStagingFiles(temporary.path);

        // The on-disk type length is an unsigned 16-bit field. A type one byte
        // beyond that representable range must be rejected transactionally.
        const std::string oversizedType(
            static_cast<std::size_t>(UINT16_MAX) + 1, 'T');
        const std::vector<JournalRecord> oversizedTypeSnapshot{
            JournalRecord{1, "WouldBeStagedAgain", Bytes("temporary")},
            JournalRecord{2, oversizedType, Bytes("invalid-type-length")}
        };

        error.clear();
        assert(!journal.Rewrite(oversizedTypeSnapshot, error));
        assert(!error.empty());
        AssertBaseline(journal, originalBytes);
        AssertNoRewriteStagingFiles(temporary.path);

        // Rejected maintenance input must not poison subsequent appends.
        std::uint64_t sequence = 0;
        assert(journal.Append("AfterRejectedRewrites", Bytes("still-healthy"), &sequence));
        assert(sequence == 2);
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
                assert(record.type == "AfterRejectedRewrites");
                assert(record.payload == Bytes("still-healthy"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
        AssertNoRewriteStagingFiles(temporary.path);
    }

    return 0;
}
