#include <GPlatform/Events/EventOutbox.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace GPlatform::Events;

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() /
        ("gplatform-outbox-immutable-envelope-" + std::to_string(nonce) + ".journal");
    const auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        auto lockPath = path;
        lockPath += ".lock";
        std::filesystem::remove(lockPath, ignored);
    };

    OutboxEvent original;
    original.id = EventId{0x1A11CE};
    original.type = "outbox.immutable-envelope";
    original.source = "producer/source";
    original.producerId = "producer-17";
    original.tenantId = "tenant-3";
    original.workspaceId = "workspace-8";
    original.projectId = "project-21";
    original.expiresAtUnixMs = 900000;
    original.channel = "events";
    original.partitionKey = "partition-4";
    original.idempotencyKey = "request-immutable-1";
    original.traceIdHex = "0123456789abcdef0123456789abcdef";
    original.spanId = "0123456789abcdef";
    original.parentSpanId = "fedcba9876543210";
    original.schemaVersion = 7;
    original.correlationId = 101;
    original.causationId = 102;
    original.sequence = 103;
    original.createdAtUnixMs = 104;
    original.publishedAtUnixMs = 105;
    original.traceFlags = 1;
    original.priority = 2;
    original.classification = 1;
    original.destinationPeer = "peer-immutable";
    original.destinationTopic = "topic-immutable";
    original.payload = {std::byte{0x10}, std::byte{0x20}, std::byte{0x30}};

    using Mutation = std::pair<std::string, std::function<void(OutboxEvent&)>>;
    const std::vector<Mutation> mutations{
        {"type", [](auto& e) { e.type += ".changed"; }},
        {"source", [](auto& e) { e.source += "/changed"; }},
        {"producerId", [](auto& e) { e.producerId += "-changed"; }},
        {"tenantId", [](auto& e) { e.tenantId += "-changed"; }},
        {"workspaceId", [](auto& e) { e.workspaceId += "-changed"; }},
        {"projectId", [](auto& e) { e.projectId += "-changed"; }},
        {"expiresAtUnixMs", [](auto& e) { ++e.expiresAtUnixMs; }},
        {"channel", [](auto& e) { e.channel += "-changed"; }},
        {"partitionKey", [](auto& e) { e.partitionKey += "-changed"; }},
        {"idempotencyKey", [](auto& e) { e.idempotencyKey += "-changed"; }},
        {"traceIdHex", [](auto& e) { e.traceIdHex[0] = 'f'; }},
        {"spanId", [](auto& e) { e.spanId[0] = 'f'; }},
        {"parentSpanId", [](auto& e) { e.parentSpanId[0] = '0'; }},
        {"schemaVersion", [](auto& e) { ++e.schemaVersion; }},
        {"correlationId", [](auto& e) { ++e.correlationId; }},
        {"causationId", [](auto& e) { ++e.causationId; }},
        {"sequence", [](auto& e) { ++e.sequence; }},
        {"createdAtUnixMs", [](auto& e) { ++e.createdAtUnixMs; }},
        {"publishedAtUnixMs", [](auto& e) { ++e.publishedAtUnixMs; }},
        {"traceFlags", [](auto& e) { ++e.traceFlags; }},
        {"priority", [](auto& e) { e.priority = 3; }},
        {"classification", [](auto& e) { e.classification = 2; }},
        {"destinationPeer", [](auto& e) { e.destinationPeer += "-changed"; }},
        {"destinationTopic", [](auto& e) { e.destinationTopic += "-changed"; }},
        {"payload", [](auto& e) { e.payload[1] = std::byte{0x7F}; }}
    };

    {
        EventOutbox outbox(path);
        bool inserted = false;
        assert(outbox.Append(original, &inserted));
        assert(inserted);

        // An exact duplicate is idempotent, but changing any immutable field
        // under the same EventId must be rejected without replacing the winner.
        inserted = true;
        assert(outbox.Append(original, &inserted));
        assert(!inserted);

        for (const auto& [field, mutate] : mutations) {
            auto conflicting = original;
            mutate(conflicting);
            inserted = true;
            assert(!outbox.Append(std::move(conflicting), &inserted) && field.size() > 0);
            assert(!inserted);
            assert(outbox.Size() == 1);
            const auto pending = outbox.Pending();
            assert(pending.size() == 1);
            assert(pending.front().type == original.type);
            assert(pending.front().source == original.source);
            assert(pending.front().payload == original.payload);
        }
    }

    // The same immutable-envelope conflict rules must hold after journal replay.
    {
        EventOutbox recovered(path);
        const auto pending = recovered.Pending();
        assert(pending.size() == 1);
        assert(pending.front().id == original.id);
        assert(pending.front().type == original.type);
        assert(pending.front().source == original.source);
        assert(pending.front().producerId == original.producerId);
        assert(pending.front().tenantId == original.tenantId);
        assert(pending.front().workspaceId == original.workspaceId);
        assert(pending.front().projectId == original.projectId);
        assert(pending.front().destinationPeer == original.destinationPeer);
        assert(pending.front().destinationTopic == original.destinationTopic);
        assert(pending.front().payload == original.payload);

        auto conflicting = original;
        conflicting.idempotencyKey += "-reused";
        bool inserted = true;
        assert(!recovered.Append(conflicting, &inserted));
        assert(!inserted);
        assert(recovered.Size() == 1);
    }

    cleanup();
    return 0;
}
