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

#define NOMINMAX
#include <windows.h>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            (L"gplatform-event-journal-failed-recovery-lock-" + std::to_wstring(stamp));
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
}

int wmain() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / L"failed-recovery.journal";

    {
        EventJournal initial(journalPath);
        assert(initial.Append("ValidRecord", Bytes("preserve-me")));
        assert(initial.LastSequence() == 1);
    }

    const auto validBytes = ReadAll(journalPath);
    assert(validBytes.size() > 4);

    // Damage the magic field, not the record tail: recovery must reject this
    // corruption instead of silently truncating or rewriting committed data.
    auto corruptBytes = validBytes;
    corruptBytes[0] ^= 0x7f;
    WriteAll(journalPath, corruptBytes);

    bool constructionRejected = false;
    try {
        EventJournal rejected(journalPath);
    } catch (const std::runtime_error&) {
        constructionRejected = true;
    }
    assert(constructionRejected);

    // A failed constructor must release its already-acquired process lease.
    // Restore the exact committed bytes and prove a fresh instance can open,
    // replay, and append without a stale-lock failure.
    WriteAll(journalPath, validBytes);
    assert(ReadAll(journalPath) == validBytes);

    {
        EventJournal recovered(journalPath);
        assert(!recovered.LastRecoveryReport().repaired);
        assert(recovered.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(recovered.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "ValidRecord");
            assert(record.payload == Bytes("preserve-me"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(recovered.Append("AfterFailedRecovery", Bytes("lock-released"), &nextSequence));
        assert(nextSequence == 2);
    }

    {
        EventJournal reopened(journalPath);
        assert(!reopened.LastRecoveryReport().repaired);
        assert(reopened.LastSequence() == 2);
    }
    return 0;
}
