#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-crash-tail-" + std::to_string(stamp));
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
}

int main() {
#ifndef _WIN32
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "abrupt-tail.journal";

    // Simulate a process dying after a committed record and a short,
    // physically incomplete next record header have reached the file.
    const pid_t child = ::fork();
    assert(child >= 0);
    if (child == 0) {
        try {
            EventJournal owner(journalPath);
            if (!owner.Append("CommittedBeforeCrash", Bytes("preserve-me"))) {
                ::_exit(20);
            }

            std::ofstream tail(journalPath, std::ios::binary | std::ios::app);
            if (!tail.good()) {
                ::_exit(21);
            }
            tail.write("TOR", 3);
            tail.flush();
            if (!tail.good()) {
                ::_exit(22);
            }
            tail.close();
            ::_exit(0); // Bypass the journal destructor, as in abrupt termination.
        } catch (...) {
            ::_exit(23);
        }
    }

    int childStatus = 0;
    pid_t waited = -1;
    do {
        waited = ::waitpid(child, &childStatus, 0);
    } while (waited < 0 && errno == EINTR);
    assert(waited == child);
    assert(WIFEXITED(childStatus));
    assert(WEXITSTATUS(childStatus) == 0);

    // Recovery must preserve the original bytes in a tail backup, truncate
    // only the incomplete suffix, and retain the committed record exactly.
    {
        EventJournal recovered(journalPath);
        const auto report = recovered.LastRecoveryReport();
        assert(report.repaired);
        assert(report.originalBytes > report.recoveredBytes);
        assert(report.originalBytes - report.recoveredBytes == 3);
        assert(report.lastValidSequence == 1);
        assert(!report.backupPath.empty());
        assert(std::filesystem::exists(report.backupPath));
        assert(std::filesystem::file_size(report.backupPath) == report.originalBytes);
        assert(std::filesystem::file_size(journalPath) == report.recoveredBytes);
        assert(recovered.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(recovered.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "CommittedBeforeCrash");
            assert(record.payload == Bytes("preserve-me"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(recovered.Append("AfterTailRecovery", Bytes("next"), &nextSequence));
        assert(nextSequence == 2);
    }

    // Reopening the repaired journal must not repeat repair or lose sequence.
    {
        EventJournal reopened(journalPath);
        assert(!reopened.LastRecoveryReport().repaired);
        assert(reopened.LastSequence() == 2);
    }
#endif
    return 0;
}
