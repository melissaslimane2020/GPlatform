#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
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
            ("gplatform-event-journal-crash-owner-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "crashed-owner.journal";

    // The child deliberately exits without running EventJournal's destructor.
    // The kernel must release its advisory lock when the owning process dies.
    const pid_t child = ::fork();
    assert(child >= 0);
    if (child == 0) {
        try {
            EventJournal owner(journalPath);
            if (!owner.Append("BeforeProcessExit", Bytes("durable-record"))) {
                ::_exit(20);
            }
            if (owner.LastSequence() != 1) {
                ::_exit(21);
            }
            ::_exit(0); // Intentionally bypass C++ destructors.
        } catch (...) {
            ::_exit(22);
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

    // A new process instance must acquire the released lease, replay the
    // committed record without sequence loss, and append the next sequence.
    {
        EventJournal recovered(journalPath);
        assert(recovered.LastSequence() == 1);

        std::string error;
        std::size_t visited = 0;
        assert(recovered.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == 1);
            assert(record.type == "BeforeProcessExit");
            assert(record.payload == Bytes("durable-record"));
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 1);

        std::uint64_t nextSequence = 0;
        assert(recovered.Append("AfterProcessCrash", Bytes("recovered"), &nextSequence));
        assert(nextSequence == 2);
        assert(recovered.LastSequence() == 2);
    }

    // Reopening again verifies that both sides of the process boundary are
    // present exactly once and that the sequence remains contiguous.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);
        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "BeforeProcessExit");
                assert(record.payload == Bytes("durable-record"));
            } else {
                assert(record.type == "AfterProcessCrash");
                assert(record.payload == Bytes("recovered"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);
    }
#endif
    return 0;
}
