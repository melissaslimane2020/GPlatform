#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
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
            ("gplatform-event-journal-append-external-loss-" + std::to_string(stamp));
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

void AssertAppendRejectsLostBackingFile(const std::filesystem::path& path,
                                        bool removeFile) {
    EventJournal journal(path);
    assert(journal.Append("First", Bytes("committed-one")));
    assert(journal.Append("Second", Bytes("committed-two")));
    assert(journal.LastSequence() == 2);

    if (removeFile) {
        std::error_code error;
        assert(std::filesystem::remove(path, error));
        assert(!error);
    } else {
        // Simulate an external truncation or replacement with an empty file.
        std::ofstream replacement(path, std::ios::binary | std::ios::trunc);
        assert(replacement.good());
        replacement.close();
        assert(replacement.good());
    }

    std::uint64_t untouchedSequence = 0xabcdu;
    const auto status = journal.AppendDetailed("MustNotCreateSequenceGap",
        Bytes("not-published"), &untouchedSequence);

    // The in-memory sequence watermark proves that committed records existed.
    // Publishing sequence 3 into a missing/empty file would create a journal
    // that reports success now but cannot be reopened or replayed later.
    assert(status == JournalAppendStatus::DurabilityUncertain);
    assert(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
    assert(journal.LastSequence() == 2);
    assert(untouchedSequence == 0xabcdu);
    assert(!journal.Append("FurtherAppend", Bytes("blocked")));
    assert(journal.LastSequence() == 2);

    std::string error;
    assert(!journal.Rewrite({}, error));
    assert(!error.empty());
}
}

int main() {
    TemporaryDirectory temporary;
    AssertAppendRejectsLostBackingFile(temporary.path / "deleted.journal", true);
    AssertAppendRejectsLostBackingFile(temporary.path / "truncated.journal", false);
    return 0;
}
