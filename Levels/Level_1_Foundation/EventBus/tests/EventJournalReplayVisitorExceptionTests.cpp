#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace GPlatform::Events;

namespace {
struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
            ("gplatform-event-journal-visitor-exception-" + std::to_string(stamp));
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
    TemporaryDirectory temporary;
    const auto journalPath = temporary.path / "visitor-exceptions.journal";

    {
        EventJournal journal(journalPath);
        assert(journal.Append("First", Bytes("one")));
        assert(journal.Append("Second", Bytes("two")));
        assert(journal.Append("Third", Bytes("three")));
        assert(journal.LastSequence() == 3);

        // Seed the per-call metric with a successful replay. A later
        // callback exception must not leave this stale peak visible.
        std::string error;
        assert(journal.Replay([](const JournalRecord&) { return true; }, error));
        assert(error.empty());
        assert(journal.LastReplayPeakBufferedBytes() > 0);

        // Replay does not convert application callback exceptions into a
        // successful early stop or a journal-corruption result. The metric
        // is reset before invoking application code, including when it throws.
        std::size_t visited = 0;
        bool exceptionPropagated = false;
        try {
            (void)journal.Replay([&](const JournalRecord& record) {
                ++visited;
                assert(record.sequence == 1);
                assert(record.type == "First");
                throw std::runtime_error("consumer callback failed");
                return true;
            }, error);
        } catch (const std::runtime_error& error) {
            exceptionPropagated = std::string_view(error.what()) == "consumer callback failed";
        }
        assert(exceptionPropagated);
        assert(visited == 1);
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 3);

        // Throw only after a later record has been decoded. Scan has already
        // accumulated a non-zero internal peak at this point, but Replay must
        // not publish partial metrics for an invocation that unwinds through
        // application code.
        visited = 0;
        exceptionPropagated = false;
        try {
            (void)journal.Replay([&](const JournalRecord& record) {
                ++visited;
                assert(record.sequence == visited);
                if (visited == 1) {
                    assert(record.type == "First");
                    return true;
                }
                assert(record.type == "Second");
                throw std::runtime_error("second-record callback failed");
                return true;
            }, error);
        } catch (const std::runtime_error& error) {
            exceptionPropagated = std::string_view(error.what()) ==
                "second-record callback failed";
        }
        assert(exceptionPropagated);
        assert(visited == 2);
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 3);

        // A callback failure is isolated to that invocation. A fresh replay
        // can still consume every durable record in order.
        visited = 0;
        error.clear();
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "First");
                assert(record.payload == Bytes("one"));
            } else if (visited == 2) {
                assert(record.type == "Second");
                assert(record.payload == Bytes("two"));
            } else {
                assert(record.type == "Third");
                assert(record.payload == Bytes("three"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(journal.LastSequence() == 3);
    }

    // Callback exceptions must not mutate the persisted journal or its
    // sequence when it is reopened by a new instance.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 3);
        std::size_t visited = 0;
        std::string error;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    // A rejected empty visitor resets the per-call replay metric and reports
    // a deterministic argument error without changing the durable journal.
    {
        EventJournal journal(journalPath);
        assert(journal.LastSequence() == 3);
        std::size_t visited = 0;
        std::string error;
        assert(journal.Replay([&](const JournalRecord&) {
            ++visited;
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
        assert(journal.LastReplayPeakBufferedBytes() > 0);

        error.clear();
        assert(!journal.Replay({}, error));
        assert(error == "Replay visitor is empty");
        assert(journal.LastReplayPeakBufferedBytes() == 0);
        assert(journal.LastSequence() == 3);

        visited = 0;
        error.clear();
        assert(journal.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 3);
    }

    return 0;
}
