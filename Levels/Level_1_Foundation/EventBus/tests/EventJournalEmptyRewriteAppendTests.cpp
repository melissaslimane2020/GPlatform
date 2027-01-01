#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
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
            ("gplatform-event-journal-empty-rewrite-" + std::to_string(stamp));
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

void VerifyEmpty(EventJournal& journal) {
    assert(journal.LastSequence() == 0);
    std::string error = "stale diagnostic";
    std::size_t visited = 0;
    assert(journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "empty-rewrite.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("BeforeCompaction", Bytes("must-be-removed")));
        assert(journal.Append("SecondRecord", Bytes("also-removed")));
        assert(journal.LastSequence() == 2);

        // Rewriting an empty snapshot is a valid compaction operation. It must
        // replace the old journal with a zero-byte file, not leave stale
        // records or preserve the previous sequence watermark.
        std::string error = "stale rewrite diagnostic";
        assert(journal.Rewrite({}, error));
        assert(error.empty());
        assert(std::filesystem::exists(journalPath));
        assert(std::filesystem::file_size(journalPath) == 0);
        VerifyEmpty(journal);

        // The same live object must be able to append from sequence one after
        // the empty rewrite, without inheriting the removed records' sequence.
        std::uint64_t sequence = 77;
        assert(journal.Append("AfterEmptyRewrite", Bytes("fresh"), &sequence));
        assert(sequence == 1);
        assert(journal.LastSequence() == 1);
    }

    // Reopening must preserve the reset-and-append result across a new process
    // lock owner, with exactly one record and no stale pre-rewrite records.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 1);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "AfterEmptyRewrite");
            assert(record.payload == Bytes("fresh"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);
    }

    return 0;
}
