#include <GPlatform/Events/Events.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <stdexcept>
#include <span>
#include <vector>

using namespace GPlatform::Events;
using namespace GPlatform::Events::Distributed;

namespace {
class Generator {
public:
    explicit Generator(std::uint64_t seed) : state_(seed) {}
    std::uint64_t Next() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 7;
        state_ ^= state_ << 17;
        return state_;
    }
    std::size_t Bounded(std::size_t limit) {
        return limit == 0 ? 0 : static_cast<std::size_t>(Next() % (limit + 1));
    }
    std::vector<std::byte> Bytes(std::size_t count) {
        std::vector<std::byte> result(count);
        for (auto& value : result) value = static_cast<std::byte>(Next() & 0xffu);
        return result;
    }
    std::string Text(std::size_t count) {
        std::string result(count, '\0');
        for (auto& value : result) value = static_cast<char>('a' + (Next() % 26));
        return result;
    }
private:
    std::uint64_t state_;
};

std::filesystem::path TempPath(const char* label) {
    static std::uint64_t serial = 0;
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        (std::string("gplatform-event-property-") + label + "-" +
         std::to_string(tick) + "-" + std::to_string(++serial) + ".journal");
}

void RemoveJournalArtifacts(const std::filesystem::path& path,
                            const std::filesystem::path& backup = {}) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lock = path;
    lock += ".lock";
    std::filesystem::remove(lock, ignored);
    if (!backup.empty()) std::filesystem::remove(backup, ignored);
}

void WriteBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    assert(output.good());
    if (!bytes.empty()) {
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    assert(output.good());
}

std::vector<std::byte> ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    const std::string raw{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    std::vector<std::byte> result;
    result.reserve(raw.size());
    for (const char value : raw)
        result.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    return result;
}

void TestFrameProperties(Generator& random) {
    for (std::uint64_t iteration = 1; iteration <= 512; ++iteration) {
        FrameHeader source;
        source.sequence = iteration;
        source.flags = static_cast<std::uint16_t>(random.Next() & 3u);
        const auto payload = random.Bytes(random.Bounded(4096));
        std::vector<std::byte> encoded;
        assert(EncodeFrame(source, payload, encoded, FrameHeaderSize + 4096));

        FrameHeader decoded;
        std::span<const std::byte> decodedPayload;
        assert(DecodeFrame(encoded, decoded, decodedPayload, FrameHeaderSize + 4096));
        assert(decoded.sequence == source.sequence);
        assert(decoded.flags == source.flags);
        assert(std::equal(decodedPayload.begin(), decodedPayload.end(), payload.begin(), payload.end()));

        std::vector<std::byte> reencoded;
        assert(EncodeFrame(decoded, decodedPayload, reencoded, FrameHeaderSize + 4096));
        assert(reencoded == encoded);

        for (std::size_t cut = 0; cut < encoded.size(); ++cut) {
            FrameHeader ignoredHeader;
            std::span<const std::byte> ignoredPayload;
            assert(!DecodeFrame(std::span<const std::byte>(encoded.data(), cut),
                                ignoredHeader, ignoredPayload, FrameHeaderSize + 4096));
        }
        auto corrupted = encoded;
        if (!corrupted.empty()) {
            corrupted.back() ^= std::byte{0x80};
            FrameHeader ignoredHeader;
            std::span<const std::byte> ignoredPayload;
            assert(!DecodeFrame(corrupted, ignoredHeader, ignoredPayload, FrameHeaderSize + 4096));
        }

        // The frame checksum covers the payload. Flip one bit at every payload
        // offset so corruption detection is not accidentally tested only at the
        // final byte of a record.
        for (std::size_t offset = FrameHeaderSize; offset < encoded.size(); ++offset) {
            auto mutatedPayload = encoded;
            mutatedPayload[offset] ^= std::byte{0x01};
            FrameHeader mutatedHeader;
            std::span<const std::byte> mutatedBytes;
            assert(!DecodeFrame(mutatedPayload, mutatedHeader, mutatedBytes,
                                FrameHeaderSize + 4096));
        }
        FrameHeader ignoredHeader;
        std::span<const std::byte> ignoredPayload;
        assert(!DecodeFrame(encoded, ignoredHeader, ignoredPayload, encoded.size() - 1));
    }

    FrameHeader header;
    header.sequence = 1;
    std::vector<std::byte> output{std::byte{0x42}};
    assert(!EncodeFrame(header, {}, output, FrameHeaderSize - 1));
    assert(!EncodeFrame(FrameHeader{}, {}, output, FrameHeaderSize));
}

void TestEnvelopeAndAcknowledgementProperties(Generator& random) {
    for (std::uint64_t iteration = 1; iteration <= 256; ++iteration) {
        EventEnvelope source;
        source.id = EventId{iteration};
        source.sequence = iteration;
        source.schemaVersion = static_cast<std::uint32_t>(1 + random.Bounded(8));
        source.correlationId = random.Next();
        source.causationId = random.Next();
        source.createdAtUnixMs = static_cast<std::int64_t>(random.Next());
        source.publishedAtUnixMs = static_cast<std::int64_t>(random.Next());
        source.traceFlags = static_cast<std::uint8_t>(random.Next());
        source.priority = static_cast<std::uint8_t>(random.Bounded(4));
        source.classification = static_cast<std::uint8_t>(random.Bounded(3));
        source.type = random.Text(1 + random.Bounded(64));
        source.source = random.Text(random.Bounded(48));
        source.producerId = random.Text(random.Bounded(48));
        source.tenantId = random.Text(random.Bounded(48));
        source.workspaceId = random.Text(random.Bounded(48));
        source.projectId = random.Text(random.Bounded(48));
        source.channel = random.Text(random.Bounded(48));
        source.partitionKey = random.Text(random.Bounded(32));
        source.idempotencyKey = random.Text(random.Bounded(48));
        source.traceIdHex = random.Text(random.Bounded(48));
        source.spanId = random.Text(random.Bounded(32));
        source.parentSpanId = random.Text(random.Bounded(32));
        source.payload = random.Bytes(random.Bounded(2048));

        std::vector<std::byte> encoded;
        assert(EncodeEventEnvelope(source, encoded, 8192));
        EventEnvelope decoded;
        assert(DecodeEventEnvelope(encoded, decoded, 8192));
        assert(decoded.id == source.id && decoded.sequence == source.sequence);
        assert(decoded.schemaVersion == source.schemaVersion && decoded.type == source.type);
        assert(decoded.correlationId == source.correlationId && decoded.causationId == source.causationId);
        assert(decoded.createdAtUnixMs == source.createdAtUnixMs);
        assert(decoded.publishedAtUnixMs == source.publishedAtUnixMs);
        assert(decoded.traceFlags == source.traceFlags && decoded.priority == source.priority);
        assert(decoded.classification == source.classification);
        assert(decoded.source == source.source && decoded.producerId == source.producerId);
        assert(decoded.tenantId == source.tenantId && decoded.workspaceId == source.workspaceId);
        assert(decoded.projectId == source.projectId && decoded.channel == source.channel);
        assert(decoded.partitionKey == source.partitionKey && decoded.idempotencyKey == source.idempotencyKey);
        assert(decoded.traceIdHex == source.traceIdHex && decoded.spanId == source.spanId);
        assert(decoded.parentSpanId == source.parentSpanId && decoded.payload == source.payload);

        for (std::size_t cut = 0; cut < encoded.size(); ++cut) {
            EventEnvelope truncated;
            assert(!DecodeEventEnvelope(
                std::span<const std::byte>(encoded.data(), cut), truncated, 8192));
        }
        EventEnvelope oversized;
        assert(!DecodeEventEnvelope(encoded, oversized, encoded.size() - 1));

        ProcessingAcknowledgement ack;
        ack.eventId = EventId{iteration};
        ack.sequence = iteration;
        ack.peerId = random.Text(1 + random.Bounded(96));
        ack.partitionKey = random.Text(random.Bounded(96));
        ack.consumerId = random.Text(1 + random.Bounded(96));
        ack.kind = (iteration & 1u) ? AcknowledgementKind::Processed
                                   : AcknowledgementKind::Duplicate;
        std::vector<std::byte> ackBytes;
        assert(EncodeAcknowledgement(ack, ackBytes, 65536));
        ProcessingAcknowledgement decodedAck;
        assert(DecodeAcknowledgement(ackBytes, decodedAck, 65536));
        assert(decodedAck.eventId == ack.eventId && decodedAck.sequence == ack.sequence);
        assert(decodedAck.peerId == ack.peerId && decodedAck.partitionKey == ack.partitionKey);
        assert(decodedAck.consumerId == ack.consumerId && decodedAck.kind == ack.kind);
        for (std::size_t cut = 0; cut < ackBytes.size(); ++cut) {
            ProcessingAcknowledgement truncated;
            assert(!DecodeAcknowledgement(
                std::span<const std::byte>(ackBytes.data(), cut), truncated, 65536));
        }
        ProcessingAcknowledgement oversizedAck;
        assert(!DecodeAcknowledgement(ackBytes, oversizedAck, ackBytes.size() - 1));
    }

    EventEnvelope maximumEnvelope;
    maximumEnvelope.id = EventId{900001};
    maximumEnvelope.sequence = 1;
    maximumEnvelope.type = std::string(4096, 'e');
    std::vector<std::byte> maximumEnvelopeBytes;
    assert(EncodeEventEnvelope(maximumEnvelope, maximumEnvelopeBytes, 65536));
    maximumEnvelope.type.push_back('x');
    assert(!EncodeEventEnvelope(maximumEnvelope, maximumEnvelopeBytes, 65536));

    EventEnvelope invalidEnvelope;
    invalidEnvelope.id = EventId{1};
    invalidEnvelope.sequence = 1;
    invalidEnvelope.type = "property.invalid";
    invalidEnvelope.priority = 5;
    std::vector<std::byte> invalidBytes;
    assert(EncodeEventEnvelope(invalidEnvelope, invalidBytes, 8192));
    EventEnvelope rejectedEnvelope;
    assert(!DecodeEventEnvelope(invalidBytes, rejectedEnvelope, 8192));
    invalidEnvelope.priority = 0;
    invalidEnvelope.classification = 4;
    assert(EncodeEventEnvelope(invalidEnvelope, invalidBytes, 8192));
    assert(!DecodeEventEnvelope(invalidBytes, rejectedEnvelope, 8192));

    ProcessingAcknowledgement maximumAck;
    maximumAck.eventId = EventId{900002};
    maximumAck.sequence = 1;
    maximumAck.peerId = std::string(4096, 'p');
    maximumAck.partitionKey = std::string(4096, 'k');
    maximumAck.consumerId = std::string(4096, 'c');
    std::vector<std::byte> maximumAckBytes;
    assert(EncodeAcknowledgement(maximumAck, maximumAckBytes, 65536));
    maximumAck.consumerId.push_back('x');
    assert(!EncodeAcknowledgement(maximumAck, maximumAckBytes, 65536));

    ProcessingAcknowledgement invalidAck;
    invalidAck.eventId = EventId{1};
    invalidAck.sequence = 1;
    invalidAck.peerId = "peer";
    invalidAck.consumerId = "consumer";
    invalidAck.kind = static_cast<AcknowledgementKind>(0xff);
    assert(!EncodeAcknowledgement(invalidAck, maximumAckBytes, 65536));
    invalidAck.kind = AcknowledgementKind::Processed;
    assert(EncodeAcknowledgement(invalidAck, maximumAckBytes, 65536));
    auto invalidAckBytes = maximumAckBytes;
    invalidAckBytes[22] = std::byte{0xff};
    ProcessingAcknowledgement rejectedAck;
    assert(!DecodeAcknowledgement(invalidAckBytes, rejectedAck, 65536));
}

void TestJournalTruncationAndChecksum() {
    const auto sourcePath = TempPath("journal-source");
    {
        EventJournal journal(sourcePath);
        const std::array<std::byte, 5> payload{
            std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40}, std::byte{0x50}};
        assert(journal.Append("PropertyRecord", payload));
        assert(journal.LastSequence() == 1);
    }
    const auto completeRecord = ReadBytes(sourcePath);
    assert(completeRecord.size() > 24);

    for (std::size_t cut = 1; cut < completeRecord.size(); ++cut) {
        const auto truncatedPath = TempPath("journal-truncated");
        WriteBytes(truncatedPath, std::vector<std::byte>(
            completeRecord.begin(), completeRecord.begin() + static_cast<std::ptrdiff_t>(cut)));
        std::filesystem::path backup;
        {
            EventJournal repaired(truncatedPath);
            assert(repaired.LastSequence() == 0);
            const auto report = repaired.LastRecoveryReport();
            assert(report.repaired && report.lastValidSequence == 0);
            assert(report.recoveredBytes == 0);
            backup = report.backupPath;
        }
        RemoveJournalArtifacts(truncatedPath, backup);
    }

    auto corrupt = completeRecord;
    corrupt.back() ^= std::byte{0x01};
    const auto corruptPath = TempPath("journal-crc");
    WriteBytes(corruptPath, corrupt);
    bool rejected = false;
    try {
        EventJournal invalid(corruptPath);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
    RemoveJournalArtifacts(corruptPath);

    const auto oversizedPath = TempPath("journal-oversized");
    std::vector<std::byte> oversizedHeader(24, std::byte{0});
    const auto put = [&oversizedHeader](std::size_t offset, std::uint64_t value, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            oversizedHeader[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xffu);
    };
    put(0, 0x4A455047, 4);
    put(4, 1, 2);
    put(6, 1, 2);
    put(8, static_cast<std::uint64_t>(EventJournal::MaxRecordPayloadBytes) + 1, 4);
    put(12, 1, 8);
    WriteBytes(oversizedPath, oversizedHeader);
    rejected = false;
    try {
        EventJournal invalid(oversizedPath);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
    RemoveJournalArtifacts(oversizedPath);
    RemoveJournalArtifacts(sourcePath);
}

void TestOutboxRoundTrips(Generator& random) {
    const auto path = TempPath("outbox");
    for (std::uint64_t iteration = 1; iteration <= 64; ++iteration) {
        OutboxEvent source;
        source.id = EventId{100000 + iteration};
        source.type = "property.generated";
        source.schemaVersion = 1 + static_cast<std::uint32_t>(random.Bounded(8));
        source.source = random.Text(random.Bounded(48));
        source.projectId = random.Text(random.Bounded(48));
        source.partitionKey = random.Text(random.Bounded(32));
        source.payload = random.Bytes(random.Bounded(2048));
        {
            EventOutbox outbox(path);
            bool inserted = false;
            assert(outbox.Append(source, &inserted) && inserted);
            const auto pending = outbox.Pending();
            assert(pending.size() == 1 && pending.front().id == source.id);
        }
        {
            EventOutbox recovered(path);
            const auto pending = recovered.Pending();
            assert(pending.size() == 1);
            assert(pending.front().id == source.id && pending.front().type == source.type);
            assert(pending.front().schemaVersion == source.schemaVersion);
            assert(pending.front().source == source.source);
            assert(pending.front().projectId == source.projectId);
            assert(pending.front().partitionKey == source.partitionKey);
            assert(pending.front().payload == source.payload);
            assert(recovered.Acknowledge(source.id));
        }
        {
            EventOutbox recovered(path);
            assert(recovered.Size() == 0);
            assert(!recovered.Append(source));
        }
        RemoveJournalArtifacts(path);
    }
}
}

int main() {
    Generator random(0xC0FFEE123456789ULL);
    TestFrameProperties(random);
    TestEnvelopeAndAcknowledgementProperties(random);
    TestJournalTruncationAndChecksum();
    TestOutboxRoundTrips(random);
    return 0;
}
