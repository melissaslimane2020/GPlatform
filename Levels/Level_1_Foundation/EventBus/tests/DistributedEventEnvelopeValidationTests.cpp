#include <GPlatform/Events/Distributed/DistributedEventEnvelope.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using GPlatform::Events::Distributed::DecodeEventEnvelope;
using GPlatform::Events::Distributed::EncodeEventEnvelope;
using GPlatform::Events::Distributed::EventEnvelope;

namespace {
EventEnvelope MakeEnvelope() {
    EventEnvelope event;
    event.id = {0x1020304050607080ULL};
    event.sequence = 42;
    event.schemaVersion = 7;
    event.correlationId = 0x1112131415161718ULL;
    event.causationId = 0x2122232425262728ULL;
    event.createdAtUnixMs = -123456789;
    event.publishedAtUnixMs = 987654321;
    event.traceFlags = 0xA5;
    event.priority = 4;
    event.classification = 3;
    event.type = "gplatform.distributed.validation";
    event.source = "unit-test";
    event.producerId = "producer-17";
    event.tenantId = "tenant-4";
    event.workspaceId = "workspace-9";
    event.projectId = "project-12";
    event.channel = "runtime.events";
    event.partitionKey = "partition-3";
    event.idempotencyKey = "idempotency-42";
    event.traceIdHex = "0123456789abcdef0123456789abcdef";
    event.spanId = "0123456789abcdef";
    event.parentSpanId = "fedcba9876543210";
    event.payload = {std::byte{0x00}, std::byte{0x7f}, std::byte{0xff}};
    return event;
}

void RoundTripsEveryField() {
    const auto source = MakeEnvelope();
    std::vector<std::byte> encoded;
    assert(EncodeEventEnvelope(source, encoded, 16 * 1024));

    EventEnvelope decoded;
    assert(DecodeEventEnvelope(encoded, decoded, 16 * 1024));
    assert(decoded.id.value == source.id.value);
    assert(decoded.sequence == source.sequence);
    assert(decoded.schemaVersion == source.schemaVersion);
    assert(decoded.correlationId == source.correlationId);
    assert(decoded.causationId == source.causationId);
    assert(decoded.createdAtUnixMs == source.createdAtUnixMs);
    assert(decoded.publishedAtUnixMs == source.publishedAtUnixMs);
    assert(decoded.traceFlags == source.traceFlags);
    assert(decoded.priority == source.priority);
    assert(decoded.classification == source.classification);
    assert(decoded.type == source.type);
    assert(decoded.source == source.source);
    assert(decoded.producerId == source.producerId);
    assert(decoded.tenantId == source.tenantId);
    assert(decoded.workspaceId == source.workspaceId);
    assert(decoded.projectId == source.projectId);
    assert(decoded.channel == source.channel);
    assert(decoded.partitionKey == source.partitionKey);
    assert(decoded.idempotencyKey == source.idempotencyKey);
    assert(decoded.traceIdHex == source.traceIdHex);
    assert(decoded.spanId == source.spanId);
    assert(decoded.parentSpanId == source.parentSpanId);
    assert(decoded.payload == source.payload);
}

void RejectsInvalidRequiredFieldsAndEnumValues() {
    auto event = MakeEnvelope();
    std::vector<std::byte> encoded;

    event.id = {};
    assert(!EncodeEventEnvelope(event, encoded, 16 * 1024));
    event = MakeEnvelope();
    event.sequence = 0;
    assert(!EncodeEventEnvelope(event, encoded, 16 * 1024));
    event = MakeEnvelope();
    event.schemaVersion = 0;
    assert(!EncodeEventEnvelope(event, encoded, 16 * 1024));
    event = MakeEnvelope();
    event.type.clear();
    assert(!EncodeEventEnvelope(event, encoded, 16 * 1024));

    for (std::uint8_t priority = 0; priority <= 4; ++priority) {
        event = MakeEnvelope();
        event.priority = priority;
        assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
        EventEnvelope decoded;
        assert(DecodeEventEnvelope(encoded, decoded, 16 * 1024));
        assert(decoded.priority == priority);
    }
    for (std::uint8_t classification = 0; classification <= 3; ++classification) {
        event = MakeEnvelope();
        event.classification = classification;
        assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
        EventEnvelope decoded;
        assert(DecodeEventEnvelope(encoded, decoded, 16 * 1024));
        assert(decoded.classification == classification);
    }

    event = MakeEnvelope();
    event.priority = 5;
    assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
    EventEnvelope decoded;
    assert(!DecodeEventEnvelope(encoded, decoded, 16 * 1024));

    event = MakeEnvelope();
    event.classification = 4;
    assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
    assert(!DecodeEventEnvelope(encoded, decoded, 16 * 1024));
}

void EnforcesStringAndFrameSizeLimits() {
    auto event = MakeEnvelope();
    std::vector<std::byte> encoded;

    event.source.assign(4096, 's');
    assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
    EventEnvelope decoded;
    assert(DecodeEventEnvelope(encoded, decoded, 16 * 1024));
    assert(decoded.source == event.source);

    event.source.push_back('x');
    assert(!EncodeEventEnvelope(event, encoded, 16 * 1024));

    event = MakeEnvelope();
    assert(EncodeEventEnvelope(event, encoded, 16 * 1024));
    assert(!DecodeEventEnvelope(encoded, EventEnvelope{}, encoded.size() - 1));
    assert(!DecodeEventEnvelope(encoded, decoded, encoded.size() - 1));

    event = MakeEnvelope();
    event.payload.assign(32, std::byte{0x5a});
    assert(!EncodeEventEnvelope(event, encoded, 32));
}

void RejectsTruncatedAndTrailingData() {
    const auto source = MakeEnvelope();
    std::vector<std::byte> encoded;
    assert(EncodeEventEnvelope(source, encoded, 16 * 1024));

    EventEnvelope decoded;
    for (std::size_t length = 0; length < encoded.size(); ++length) {
        assert(!DecodeEventEnvelope(
            std::span<const std::byte>(encoded.data(), length), decoded, 16 * 1024));
    }

    auto withTrailingByte = encoded;
    withTrailingByte.push_back(std::byte{0});
    assert(!DecodeEventEnvelope(withTrailingByte, decoded, 16 * 1024));
}
} // namespace

int main() {
    RoundTripsEveryField();
    RejectsInvalidRequiredFieldsAndEnumValues();
    EnforcesStringAndFrameSizeLimits();
    RejectsTruncatedAndTrailingData();
}
