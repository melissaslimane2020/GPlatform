#include <GPlatform/Events/EventJournal.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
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
            ("gplatform-event-journal-process-lock-" + std::to_string(stamp));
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
    const auto journalPath = temporary.path / "exclusive-owner.journal";

    {
        EventJournal owner(journalPath);
        assert(owner.Append("OwnerRecord", Bytes("first")));
        assert(owner.LastSequence() == 1);

        // A second live EventJournal instance must not acquire the same
        // journal lease, even in the same process. Failed acquisition must
        // not alter the journal or release the first instance's ownership.
        bool competingOpenRejected = false;
        try {
            EventJournal competing(journalPath);
        } catch (const std::runtime_error&) {
            competingOpenRejected = true;
        }
        assert(competingOpenRejected);
        assert(owner.LastSequence() == 1);

        // The original owner remains fully usable after the failed attempt.
        assert(owner.Append("OwnerContinues", Bytes("second")));
        assert(owner.LastSequence() == 2);
    }

    // Releasing the first instance must release its OS lease. A fresh owner
    // can then reopen, replay the complete sequence, and append contiguously.
    {
        EventJournal reopened(journalPath);
        assert(reopened.LastSequence() == 2);

        std::string error;
        std::size_t visited = 0;
        assert(reopened.Replay([&](const JournalRecord& record) {
            ++visited;
            assert(record.sequence == visited);
            if (visited == 1) {
                assert(record.type == "OwnerRecord");
                assert(record.payload == Bytes("first"));
            } else {
                assert(record.type == "OwnerContinues");
                assert(record.payload == Bytes("second"));
            }
            return true;
        }, error));
        assert(error.empty());
        assert(visited == 2);

        assert(reopened.Append("AfterRelease", Bytes("third")));
        assert(reopened.LastSequence() == 3);
    }

    {
        EventJournal finalOpen(journalPath);
        assert(finalOpen.LastSequence() == 3);
    }

    return 0;
}
