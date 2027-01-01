#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-oversized-header-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void PutLittleEndian(std::array<char, 24>& header, std::size_t offset,
                     std::uint64_t value, unsigned width) {
    assert(offset + width <= header.size());
    for (unsigned index = 0; index < width; ++index) {
        header[offset + index] =
            static_cast<char>((value >> (index * 8)) & 0xffu);
    }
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

void VerifyOversizedPayloadLengthIsRejected(const std::filesystem::path& directory,
                                            std::uint32_t payloadLength,
                                            const std::string& caseName) {
    const auto journalPath = directory / (caseName + ".journal");
    std::array<char, 24> header{};
    PutLittleEndian(header, 0, 0x4A455047u, 4); // journal magic
    PutLittleEndian(header, 4, 1, 2);           // supported format version
    PutLittleEndian(header, 6, 4, 2);           // non-empty event type
    PutLittleEndian(header, 8, payloadLength, 4);
    PutLittleEndian(header, 12, 1, 8);          // first sequence

    {
        std::ofstream output(journalPath, std::ios::binary | std::ios::trunc);
        assert(output.good());
        output.write(header.data(), static_cast<std::streamsize>(header.size()));
        output.flush();
        assert(static_cast<bool>(output));
    }

    const auto original = ReadFile(journalPath);
    assert(original.size() == header.size());

    bool rejected = false;
    try {
        EventJournal journal(journalPath);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    assert(rejected);
    // An impossible record length is malformed input, not an incomplete tail.
    // Recovery must not truncate the header or create a misleading backup.
    assert(ReadFile(journalPath) == original);
    const auto backupPrefix = journalPath.filename().string() + ".tail-backup.";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        assert(entry.path().filename().string().compare(0, backupPrefix.size(),
                                                        backupPrefix) != 0);
    }
}
}

int main() {
    TemporaryDirectory temporary;

    VerifyOversizedPayloadLengthIsRejected(
        temporary.path, EventJournal::MaxRecordPayloadBytes + 1u,
        "one-byte-over-limit");
    VerifyOversizedPayloadLengthIsRejected(
        temporary.path, UINT32_MAX,
        "maximum-encoded-length");

    return 0;
}
