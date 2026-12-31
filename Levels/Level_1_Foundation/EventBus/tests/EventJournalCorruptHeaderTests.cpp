#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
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
            ("gplatform-event-journal-corrupt-header-" + std::to_string(stamp));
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

void SetLittleEndian(std::vector<char>& bytes, std::size_t offset,
                     std::uint64_t value, unsigned width) {
    assert(offset + width <= bytes.size());
    for (unsigned index = 0; index < width; ++index) {
        bytes[offset + index] =
            static_cast<char>((value >> (index * 8)) & 0xff);
    }
}

void AssertNoTailBackup(const std::filesystem::path& directory,
                        const std::string& journalName) {
    const auto prefix = journalName + ".tail-backup.";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        assert(entry.path().filename().string().compare(0, prefix.size(), prefix) != 0);
    }
}

void VerifyCorruptionIsRejected(const std::filesystem::path& directory,
                                const std::string& caseName,
                                std::size_t offset, std::uint64_t replacement,
                                unsigned width) {
    const auto journalPath = directory / (caseName + ".journal");

    {
        EventJournal journal(journalPath);
        assert(journal.Append("First", Bytes("one")));
        assert(journal.Append("Second", Bytes("two")));
        assert(journal.LastSequence() == 2);
    }

    const auto original = ReadFile(journalPath);
    auto damaged = original;
    SetLittleEndian(damaged, offset, replacement, width);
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
    // Header corruption is not an incomplete tail. Opening must refuse it
    // without truncating, rewriting, or manufacturing a recovery backup.
    assert(ReadFile(journalPath) == corrupted);
    AssertNoTailBackup(directory, caseName);
}
}

int main() {
    TemporaryDirectory temporary;

    constexpr std::size_t firstRecordBytes = 24 + 5 + 3;
    constexpr std::size_t secondHeaderOffset = firstRecordBytes;

    // Corrupt the first record's fixed header fields independently.
    VerifyCorruptionIsRejected(temporary.path, "bad-magic", 0,
                               0x4A455046u, 4);
    VerifyCorruptionIsRejected(temporary.path, "bad-version", 4, 2, 2);
    VerifyCorruptionIsRejected(temporary.path, "empty-type", 6, 0, 2);
    VerifyCorruptionIsRejected(temporary.path, "first-sequence-gap", 12, 2, 8);

    // The second record must continue the sequence established by the first.
    VerifyCorruptionIsRejected(temporary.path, "middle-sequence-gap",
                               secondHeaderOffset + 12, 3, 8);

    return 0;
}
