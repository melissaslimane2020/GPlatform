#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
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
            ("gplatform-event-journal-post-open-header-validation-" + std::to_string(stamp));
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

std::vector<char> ReadFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void WriteFile(const std::filesystem::path& path, const std::vector<char>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    assert(output.good());
}
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "post-open-header-validation.journal";
    EventJournal journal(journalPath);

    assert(journal.Append("First", Bytes("one")));
    assert(journal.Append("Second", Bytes("two")));
    assert(journal.LastSequence() == 2);
    const auto original = ReadFile(journalPath);

    // The journal object is already open. Replacing the first record's magic
    // must be detected by Replay, not hidden by the cached in-memory sequence.
    auto invalidMagic = original;
    invalidMagic[0] ^= 0x01;
    WriteFile(journalPath, invalidMagic);

    std::size_t visited = 0;
    std::string error = "stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    assert(error == "Invalid journal header or record exceeds configured size limit");
    assert(visited == 0);
    assert(journal.LastReplayPeakBufferedBytes() == 0);
    assert(journal.LastSequence() == 2);
    assert(ReadFile(journalPath) == invalidMagic);

    // A structurally valid header with a non-contiguous sequence is a
    // different failure mode from bad magic and must stop before record two.
    constexpr std::size_t headerBytes = 24;
    constexpr std::size_t firstRecordBytes = headerBytes + 5 + 3;
    auto invalidSequence = original;
    constexpr std::uint64_t wrongSequence = 9;
    for (unsigned i = 0; i < 8; ++i) {
        invalidSequence[firstRecordBytes + 12 + i] =
            static_cast<char>((wrongSequence >> (i * 8)) & 0xff);
    }
    WriteFile(journalPath, invalidSequence);

    visited = 0;
    error = "another stale diagnostic";
    assert(!journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == 1);
        assert(record.type == "First");
        assert(record.payload == Bytes("one"));
        return true;
    }, error));
    assert(error == "Non-contiguous journal sequence");
    assert(visited == 1);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("First").size() + Bytes("one").size());
    assert(journal.LastSequence() == 2);
    assert(ReadFile(journalPath) == invalidSequence);

    // A failed replay must not poison the journal object. Restoring the exact
    // original bytes permits a complete replay without reopening it.
    WriteFile(journalPath, original);
    visited = 0;
    error = "must be cleared";
    assert(journal.Replay([&](const JournalRecord& record) {
        ++visited;
        assert(record.sequence == visited);
        if (visited == 1) {
            assert(record.type == "First");
            assert(record.payload == Bytes("one"));
        } else {
            assert(record.type == "Second");
            assert(record.payload == Bytes("two"));
        }
        return true;
    }, error));
    assert(error.empty());
    assert(visited == 2);
    assert(journal.LastReplayPeakBufferedBytes() ==
        std::string("Second").size() + Bytes("two").size());
    assert(journal.LastSequence() == 2);
    assert(ReadFile(journalPath) == original);

    return 0;
}
