#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <stdexcept>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-checksum-corruption-" + std::to_string(stamp));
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
    std::vector<char> result;
    char value = 0;
    while (input.get(value)) {
        result.push_back(value);
    }
    assert(input.eof());
    return result;
}

void WriteFile(const std::filesystem::path& path, const std::vector<char>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    assert(static_cast<bool>(output));
}

void VerifyChecksumCorruptionIsRejected(const std::filesystem::path& directory,
                                        const std::string& caseName,
                                        std::size_t offset) {
    const auto journalPath = directory / (caseName + ".journal");

    {
        EventJournal journal(journalPath);
        assert(journal.Append("Data", Bytes("value")));
        assert(journal.LastSequence() == 1);
    }

    const auto original = ReadFile(journalPath);
    assert(offset < original.size());

    auto damaged = original;
    damaged[offset] = static_cast<char>(
        static_cast<unsigned char>(damaged[offset]) ^ 0x01u);
    WriteFile(journalPath, damaged);
    const auto corrupted = ReadFile(journalPath);
    assert(corrupted == damaged);

    bool rejected = false;
    try {
        EventJournal journal(journalPath);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    assert(rejected);
    // A checksum mismatch is corruption, not a recoverable incomplete tail.
    // Opening must preserve the exact damaged bytes and must not publish a
    // tail-recovery backup that could imply the record was safely repaired.
    assert(ReadFile(journalPath) == corrupted);
    const auto backupPrefix = journalPath.filename().string() + ".tail-backup.";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        assert(entry.path().filename().string().compare(0, backupPrefix.size(),
                                                        backupPrefix) != 0);
    }
}
}

int main() {
    TemporaryDirectory temporary;

    constexpr std::size_t headerBytes = 24;
    constexpr std::size_t checksumOffset = 20;
    constexpr std::size_t typeOffset = headerBytes;
    constexpr std::size_t payloadOffset = headerBytes + 4; // "Data"

    // Exercise every byte of the stored CRC, event type, and payload.
    // A one-bit mutation at any position must be rejected rather than silently
    // replayed or treated as a repairable incomplete tail.
    for (std::size_t byte = 0; byte < 4; ++byte) {
        VerifyChecksumCorruptionIsRejected(
            temporary.path, "stored-crc-" + std::to_string(byte),
            checksumOffset + byte);
    }
    for (std::size_t byte = 0; byte < 4; ++byte) {
        VerifyChecksumCorruptionIsRejected(
            temporary.path, "record-type-" + std::to_string(byte),
            typeOffset + byte);
    }
    for (std::size_t byte = 0; byte < 5; ++byte) {
        VerifyChecksumCorruptionIsRejected(
            temporary.path, "record-payload-" + std::to_string(byte),
            payloadOffset + byte);
    }

    return 0;
}
