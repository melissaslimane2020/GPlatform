#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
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
            ("gplatform-event-journal-committed-corruption-matrix-" + std::to_string(stamp));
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

std::vector<char> ReadAll(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input.good());
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void WriteAll(const std::filesystem::path& path, const std::vector<char>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    assert(output.good());
}

void VerifyCommittedCorruptionIsNeverTailRepaired(
    const std::filesystem::path& directory,
    std::string_view caseName,
    std::size_t corruptOffset) {
    const auto journalPath = directory / (std::string(caseName) + ".journal");
    {
        EventJournal initial(journalPath);
        assert(initial.Append("CommittedRecord", Bytes("immutable-committed-data")));
        assert(initial.LastSequence() == 1);
    }

    const auto validBytes = ReadAll(journalPath);
    // The fixed v1 header is 24 bytes: magic, version, lengths, sequence, CRC.
    assert(validBytes.size() > 24);
    assert(corruptOffset < 24);

    auto corruptBytes = validBytes;
    corruptBytes[corruptOffset] ^= 0x01;
    WriteAll(journalPath, corruptBytes);
    const auto rejectedBytes = ReadAll(journalPath);

    bool rejected = false;
    try {
        EventJournal invalid(journalPath);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
    assert(ReadAll(journalPath) == rejectedBytes);

    const auto backupPrefix = journalPath.filename().string() + ".tail-backup.";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto filename = entry.path().filename().string();
        assert(filename.compare(0, backupPrefix.size(), backupPrefix) != 0);
    }

    // Failed construction must release its process lease. Restore the original
    // committed bytes and prove they can be replayed and appended immediately.
    WriteAll(journalPath, validBytes);
    {
        EventJournal restored(journalPath);
        assert(!restored.LastRecoveryReport().repaired);
        assert(restored.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(restored.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "CommittedRecord");
            assert(record.payload == Bytes("immutable-committed-data"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(restored.Append("AfterRejectedCorruption", Bytes(caseName), &nextSequence));
        assert(nextSequence == 2);
    }

    EventJournal reopened(journalPath);
    assert(reopened.LastSequence() == 2);
    assert(!reopened.LastRecoveryReport().repaired);
}
}

int main() {
    TemporaryDirectory temporary;

    // Exercise every byte of the committed integrity fields. Length fields
    // (offsets 6-11) are deliberately excluded: without a header checksum,
    // corrupting a length can be indistinguishable from a genuinely torn tail.
    for (std::size_t offset = 0; offset < 4; ++offset) {
        VerifyCommittedCorruptionIsNeverTailRepaired(
            temporary.path, "magic-" + std::to_string(offset), offset);
    }
    for (std::size_t offset = 4; offset < 6; ++offset) {
        VerifyCommittedCorruptionIsNeverTailRepaired(
            temporary.path, "version-" + std::to_string(offset), offset);
    }
    for (std::size_t offset = 12; offset < 20; ++offset) {
        VerifyCommittedCorruptionIsNeverTailRepaired(
            temporary.path, "sequence-" + std::to_string(offset), offset);
    }
    for (std::size_t offset = 20; offset < 24; ++offset) {
        VerifyCommittedCorruptionIsNeverTailRepaired(
            temporary.path, "checksum-" + std::to_string(offset), offset);
    }
    return 0;
}
