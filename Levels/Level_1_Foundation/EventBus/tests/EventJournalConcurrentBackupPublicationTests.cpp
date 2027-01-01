#include <GPlatform/Events/EventJournal.hpp>

#include <array>
#include <barrier>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-concurrent-backup-publication-" + std::to_string(stamp));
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
}

int main() {
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "events.journal";
    const auto backupPath = temporary.path / "shared.backup";

    EventJournal journal(journalPath);
    assert(journal.Append("Baseline", Bytes("one-durable-snapshot")));
    assert(journal.Append("Second", Bytes("two-durable-snapshot")));
    assert(journal.LastSequence() == 2);
    const auto expectedBytes = ReadBytes(journalPath);

    // Both callers begin together and contend to publish the same create-only
    // destination. Exactly one may publish; the other must observe the
    // already-existing destination rather than overwrite it or leave staging
    // debris behind.
    std::barrier start(3);
    std::array<bool, 2> succeeded{false, false};
    std::array<std::string, 2> errors;

    std::thread first([&] {
        start.arrive_and_wait();
        succeeded[0] = journal.BackupTo(backupPath, errors[0]);
    });
    std::thread second([&] {
        start.arrive_and_wait();
        succeeded[1] = journal.BackupTo(backupPath, errors[1]);
    });

    start.arrive_and_wait();
    first.join();
    second.join();

    assert(succeeded[0] != succeeded[1]);
    const std::size_t successfulCalls =
        static_cast<std::size_t>(succeeded[0]) + static_cast<std::size_t>(succeeded[1]);
    assert(successfulCalls == 1);
    assert(succeeded[0] ? errors[0].empty() : !errors[0].empty());
    assert(succeeded[1] ? errors[1].empty() : !errors[1].empty());

    // The winner must publish a complete byte-for-byte snapshot, and the
    // losing call must not replace it with a partial or different image.
    assert(std::filesystem::exists(backupPath));
    assert(ReadBytes(backupPath) == expectedBytes);
    assert(journal.LastSequence() == 2);

    std::size_t backupArtifacts = 0;
    for (const auto& entry : std::filesystem::directory_iterator(temporary.path)) {
        const auto name = entry.path().filename().string();
        if (name == "shared.backup") {
            ++backupArtifacts;
        }
        assert(name.find("shared.backup.staging.") != 0);
    }
    assert(backupArtifacts == 1);

    // A later independent backup to a fresh destination remains possible,
    // proving that the rejected contender did not poison the journal.
    const auto secondBackup = temporary.path / "later.backup";
    std::string error = "stale diagnostic";
    assert(journal.BackupTo(secondBackup, error));
    assert(error.empty());
    assert(ReadBytes(secondBackup) == expectedBytes);

    return 0;
}
