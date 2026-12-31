#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-retry-compaction-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    constexpr EventId attemptedId{0xC04A01};
    constexpr EventId resetId{0xC04A02};
    constexpr EventId acknowledgedId{0xC04A03};

    {
        EventOutbox outbox(path);

        OutboxEvent attempted;
        attempted.id = attemptedId;
        attempted.type = "retry.compaction.attempted";
        attempted.destinationPeer = "compaction-peer";
        attempted.destinationTopic = "compaction-topic";
        attempted.payload = {std::byte{0x11}, std::byte{0x22}};
        assert(outbox.Append(attempted));
        assert(outbox.RecordAttempt(attemptedId, 100, 150, 175));
        assert(outbox.ScheduleRetry(attemptedId, 225, "transport unavailable"));

        OutboxEvent reset;
        reset.id = resetId;
        reset.type = "retry.compaction.reset";
        reset.destinationPeer = "compaction-peer";
        assert(outbox.Append(reset));
        assert(outbox.RecordAttempt(resetId, 200, 250, 275));
        assert(outbox.ResetRetry(resetId, 300, "operator reset"));

        OutboxEvent acknowledged;
        acknowledged.id = acknowledgedId;
        acknowledged.type = "retry.compaction.acknowledged";
        assert(outbox.Append(acknowledged));
        assert(outbox.Acknowledge(acknowledgedId));

        const auto before = outbox.MaintenanceMetrics();
        std::string error;
        assert(outbox.CompactRetention(error));
        assert(error.empty());
        assert(outbox.RetentionCompactionHealthy());

        const auto after = outbox.MaintenanceMetrics();
        assert(after.compactions == before.compactions + 1);
        assert(after.acknowledgementsSinceCompaction == 0);
        assert(after.retainedEventIdentities >= 3);
    }

    // Compaction must preserve the complete retry transition state, not just
    // the original event envelope, across a fresh journal recovery.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 2);

        assert(pending[0].id == attemptedId);
        assert(pending[0].retryAttempts == 1);
        assert(pending[0].lastAttemptAtUnixMs == 100);
        assert(pending[0].ackDeadlineUnixMs == 0);
        assert(pending[0].nextAttemptAtUnixMs == 225);
        assert(pending[0].lastError == "transport unavailable");
        assert(pending[0].payload == (std::vector<std::byte>{
            std::byte{0x11}, std::byte{0x22}}));

        assert(pending[1].id == resetId);
        assert(pending[1].retryAttempts == 0);
        assert(pending[1].lastAttemptAtUnixMs == 0);
        assert(pending[1].ackDeadlineUnixMs == 0);
        assert(pending[1].nextAttemptAtUnixMs == 300);
        assert(pending[1].lastError == "operator reset");

        // The acknowledged identity remains retained after compaction and
        // recovery, preventing accidental reuse of its EventId.
        OutboxEvent reused;
        reused.id = acknowledgedId;
        reused.type = "retry.compaction.acknowledged";
        assert(!recovered.Append(reused));
        assert(recovered.Size() == 2);
    }

    cleanup();
    return 0;
}
