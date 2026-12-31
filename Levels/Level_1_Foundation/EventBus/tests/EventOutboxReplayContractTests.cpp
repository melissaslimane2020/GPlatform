#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <string>
#include <utility>
#include <vector>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-replay-contract-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId firstId{0xBACC21};
    constexpr EventId secondId{0xBACC22};
    constexpr EventId thirdId{0xBACC23};

    {
        EventOutbox outbox(path);
        for (const auto& [id, type] : {
                 std::pair{thirdId, "replay.third"},
                 std::pair{firstId, "replay.first"},
                 std::pair{secondId, "replay.second"}}) {
            OutboxEvent event;
            event.id = id;
            event.type = type;
            assert(outbox.Append(event));
        }

        // A missing visitor is rejected without consuming or acknowledging data.
        assert(!outbox.Replay({}));
        assert(outbox.Size() == 3);

        // A visitor rejection must stop the traversal immediately and report
        // failure; records already visited remain pending until explicitly ACKed.
        std::vector<EventId> visited;
        const bool completed = outbox.Replay([&](const OutboxEvent& event) {
            visited.push_back(event.id);
            return visited.size() < 2;
        });
        assert(!completed);
        assert(visited.size() == 2);
        assert(visited[0] == firstId);
        assert(visited[1] == secondId);
        assert(outbox.Size() == 3);

        // A subsequent successful replay sees the complete, stable EventId order.
        visited.clear();
        assert(outbox.Replay([&](const OutboxEvent& event) {
            visited.push_back(event.id);
            return true;
        }));
        assert(visited.size() == 3);
        assert(visited[0] == firstId);
        assert(visited[1] == secondId);
        assert(visited[2] == thirdId);
        assert(outbox.Size() == 3);
    }

    // Early termination and successful observation are non-destructive across
    // process-style reopen/recovery; only explicit acknowledgement removes data.
    {
        EventOutbox recovered(path);
        std::vector<EventId> visited;
        assert(recovered.Replay([&](const OutboxEvent& event) {
            visited.push_back(event.id);
            return true;
        }));
        assert(visited.size() == 3);
        assert(visited[0] == firstId);
        assert(visited[1] == secondId);
        assert(visited[2] == thirdId);

        assert(recovered.Acknowledge(secondId));
        visited.clear();
        assert(recovered.Replay([&](const OutboxEvent& event) {
            visited.push_back(event.id);
            return true;
        }));
        assert(visited.size() == 2);
        assert(visited[0] == firstId);
        assert(visited[1] == thirdId);
    }

    {
        EventOutbox recoveredAgain(path);
        const auto pending = recoveredAgain.Pending();
        assert(pending.size() == 2);
        assert(pending[0].id == firstId);
        assert(pending[1].id == thirdId);
        assert(recoveredAgain.Acknowledge(firstId));
        assert(recoveredAgain.Acknowledge(thirdId));
        assert(recoveredAgain.Size() == 0);
    }

    cleanup();
    return 0;
}
