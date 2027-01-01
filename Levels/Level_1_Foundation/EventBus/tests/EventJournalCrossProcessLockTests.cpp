#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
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
            ("gplatform-event-journal-cross-process-lock-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "cross-process-owner.journal";

    {
        EventJournal owner(journalPath);
        assert(owner.Append("ParentRecord", Bytes("parent-owned")));
        assert(owner.LastSequence() == 1);

        // A separate process must not open a journal whose sidecar lease is
        // held by the parent. The child attempts a fresh OS lock acquisition.
        const pid_t child = ::fork();
        assert(child >= 0);
        if (child == 0) {
            try {
                EventJournal competing(journalPath);
                ::_exit(10); // The second process incorrectly acquired ownership.
            } catch (const std::runtime_error&) {
                ::_exit(0); // Expected: the parent's process lease is exclusive.
            } catch (...) {
                ::_exit(11); // Unexpected failure is not accepted as lock coverage.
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

        // A rejected cross-process open must leave the existing owner usable
        // and must not consume or corrupt the next sequence number.
        std::uint64_t nextSequence = 0;
        assert(owner.Append("ParentContinues", Bytes("still-owned"), &nextSequence));
        assert(nextSequence == 2);
        assert(owner.LastSequence() == 2);
    }

    // Once the parent releases its lease, a new instance can replay the exact
    // two committed records and continue the contiguous sequence.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::string error;
        std::size_t replayed = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++replayed;
            assert(record.sequence == replayed);
            if (replayed == 1) {
                assert(record.type == "ParentRecord");
                assert(record.payload == Bytes("parent-owned"));
            } else {
                assert(record.type == "ParentContinues");
                assert(record.payload == Bytes("still-owned"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(replayed == 2);
    }
#endif
    return 0;
}
