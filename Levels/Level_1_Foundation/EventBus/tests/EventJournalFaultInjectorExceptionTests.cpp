#include <GPlatform/Events/EventJournal.hpp>

#include <iostream>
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
            ("gplatform-event-journal-fault-exceptions-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void Check(bool condition, const char* expression, int line) {
    if (!condition) {
        throw std::runtime_error("EventJournalFaultInjectorExceptionTests failed at line " +
            std::to_string(line) + ": " + expression);
    }
}
#define CHECK(condition) Check(static_cast<bool>(condition), #condition, __LINE__)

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
    try {
    TemporaryDirectory temporary;
    const auto beforeWritePath = temporary.path / "before-write.journal";

    // A throwing pre-write fault injector is contained by AppendDetailed:
    // no record is created and the next sequence remains available.
    {
        bool throwBeforeWrite = true;
        EventJournal journal(beforeWritePath, [&throwBeforeWrite](JournalFaultPoint point) -> bool {
            if (point == JournalFaultPoint::BeforeWrite && throwBeforeWrite) {
                throwBeforeWrite = false;
                throw std::runtime_error("injected pre-write failure");
            }
            return false;
        });

        std::uint64_t sequence = 91;
        CHECK(journal.AppendDetailed("NotCommitted", Bytes("payload"), &sequence) ==
            JournalAppendStatus::NotCommitted);
        CHECK(journal.LastAppendStatus() == JournalAppendStatus::NotCommitted);
        CHECK(journal.LastSequence() == 0);
        CHECK(sequence == 91);
        CHECK(std::filesystem::exists(beforeWritePath));
        CHECK(std::filesystem::file_size(beforeWritePath) == 0);
        CHECK(journal.Append("Committed", Bytes("after-failure"), &sequence));
        CHECK(sequence == 1);
        CHECK(journal.LastSequence() == 1);
    }

    {
        EventJournal reopened(beforeWritePath);
        CHECK(reopened.LastSequence() == 1);
        std::string error;
        std::size_t records = 0;
        CHECK(reopened.Replay([&](const JournalRecord& record) {
            ++records;
            CHECK(record.sequence == 1);
            CHECK(record.type == "Committed");
            CHECK(record.payload == Bytes("after-failure"));
            return true;
        }, error));
        CHECK(error.empty());
        CHECK(records == 1);
    }

    const auto afterWritePath = temporary.path / "after-write.journal";

    // A throwing post-write fault injector is a durability-uncertain result:
    // the sequence is consumed in this instance and further appends are
    // blocked until the journal is reopened and its durable contents replayed.
    {
        EventJournal journal(afterWritePath, [](JournalFaultPoint point) -> bool {
            if (point == JournalFaultPoint::AfterWriteBeforeFlush) {
                throw std::runtime_error("injected uncertain durability");
            }
            return false;
        });

        std::uint64_t sequence = 0;
        CHECK(journal.AppendDetailed("Uncertain", Bytes("persisted-candidate"), &sequence) ==
            JournalAppendStatus::DurabilityUncertain);
        CHECK(journal.LastAppendStatus() == JournalAppendStatus::DurabilityUncertain);
        CHECK(journal.LastSequence() == 1);
        CHECK(sequence == 0);
        CHECK(journal.AppendDetailed("MustNotAppend", Bytes("blocked")) ==
            JournalAppendStatus::DurabilityUncertain);
        CHECK(journal.LastSequence() == 1);
    }

    {
        EventJournal reopened(afterWritePath);
        CHECK(reopened.LastSequence() == 1);
        std::string error;
        std::size_t records = 0;
        CHECK(reopened.Replay([&](const JournalRecord& record) {
            ++records;
            CHECK(record.sequence == 1);
            CHECK(record.type == "Uncertain");
            CHECK(record.payload == Bytes("persisted-candidate"));
            return true;
        }, error));
        CHECK(error.empty());
        CHECK(records == 1);
        CHECK(reopened.Append("AfterRecovery", Bytes("next")));
        CHECK(reopened.LastSequence() == 2);
    }

    return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\\n';
        return 1;
    }
}
