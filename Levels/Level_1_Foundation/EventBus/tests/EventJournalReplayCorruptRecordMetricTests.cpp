#include <GPlatform/Events/EventJournal.hpp>

#include <iostream>
#include <stdexcept>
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
            ("gplatform-event-journal-replay-corrupt-metric-" + std::to_string(stamp));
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
void Check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error(
            "EventJournalReplayCorruptRecordMetricTests failed at line " + std::to_string(line) + ": " + expression);
    }
}
#define CHECK(condition) Check(static_cast<bool>(condition), #condition, __LINE__)

}

int main() {
    try {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "corrupt-metric.journal";

    {
        EventJournal journal(journalPath);
        CHECK(journal.Append("Short", Bytes("a")));
        CHECK(journal.Append("Corrupt", Bytes("payload")));
        CHECK(journal.LastSequence() == 2);
    }

    // The second record's payload starts after its fixed 24-byte header and
    // seven-byte type. Flip a payload bit without changing the record length.
    const auto originalSize = std::filesystem::file_size(journalPath);
    {
        std::fstream file(journalPath, std::ios::binary | std::ios::in | std::ios::out);
        CHECK(file.good());
        const auto corruptPayloadOffset = std::streamoff(24 + 5 + 1 + 24 + 7);
        file.seekg(corruptPayloadOffset);
        char value = 0;
        file.read(&value, 1);
        CHECK(file.gcount() == 1);
        value = static_cast<char>(value ^ 0x01);
        file.seekp(corruptPayloadOffset);
        file.write(&value, 1);
        file.flush();
        CHECK(file.good());
    }
    CHECK(std::filesystem::file_size(journalPath) == originalSize);

    EventJournal journal(journalPath);
    std::string error;
    std::size_t visited = 0;
    CHECK(!journal.Replay([&](const JournalRecord& record) {
        ++visited;
        CHECK(record.sequence == 1);
        CHECK(record.type == "Short");
        CHECK(record.payload == Bytes("a"));
        return true;
    }, error));

    CHECK(error == "Journal checksum mismatch (corruption is not auto-repaired)");
    CHECK(visited == 1); // The corrupt record is rejected before visitor delivery.
    // The parser still allocated the corrupt record's type and payload before
    // checksum validation, so peak accounting must include those buffers.
    CHECK(journal.LastReplayPeakBufferedBytes() == 14);
    CHECK(journal.LastSequence() == 2);
    CHECK(std::filesystem::file_size(journalPath) == originalSize);

    // Repeating a failed replay must report the same metric, not stale data
    // from a prior successful or partial invocation.
    error.clear();
    visited = 0;
    CHECK(!journal.Replay([&](const JournalRecord&) {
        ++visited;
        return true;
    }, error));
    CHECK(error == "Journal checksum mismatch (corruption is not auto-repaired)");
    CHECK(visited == 1);
    CHECK(journal.LastReplayPeakBufferedBytes() == 14);
    CHECK(journal.LastSequence() == 2);

    return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
