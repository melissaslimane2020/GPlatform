#include <GPlatform/Events/Distributed/DistributedEventAcknowledgement.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace GPlatform::Events::Distributed;

namespace {
bool Same(const ProcessingAcknowledgement& left, const ProcessingAcknowledgement& right) {
    return left.eventId == right.eventId &&
           left.sequence == right.sequence &&
           left.peerId == right.peerId &&
           left.partitionKey == right.partitionKey &&
           left.consumerId == right.consumerId &&
           left.kind == right.kind;
}

void RoundTripProperty() {
    for (std::uint64_t i = 1; i <= 256; ++i) {
        ProcessingAcknowledgement original;
        original.eventId = {i * 17};
        original.sequence = i * 101;
        original.peerId = "peer-" + std::to_string(i);
        original.partitionKey = "partition-" + std::to_string(i % 13);
        original.consumerId = "consumer-" + std::to_string(i % 7);
        original.kind = (i % 2 == 0) ? AcknowledgementKind::Duplicate
                                     : AcknowledgementKind::Processed;

        std::vector<std::byte> encoded;
        assert(EncodeAcknowledgement(original, encoded));

        ProcessingAcknowledgement decoded;
        assert(DecodeAcknowledgement(encoded, decoded));
        assert(Same(original, decoded));
    }
}

void BoundaryAndSizeProperties() {
    ProcessingAcknowledgement maximum;
    maximum.eventId = {1};
    maximum.sequence = 1;
    maximum.peerId.assign(4096, 'p');
    maximum.partitionKey.assign(4096, 't');
    maximum.consumerId.assign(4096, 'c');

    std::vector<std::byte> encoded;
    assert(EncodeAcknowledgement(maximum, encoded, 12317));
    ProcessingAcknowledgement decoded;
    assert(DecodeAcknowledgement(encoded, decoded, 12317));
    assert(Same(maximum, decoded));

    maximum.peerId.push_back('x');
    assert(!EncodeAcknowledgement(maximum, encoded));

    ProcessingAcknowledgement valid;
    valid.eventId = {9};
    valid.sequence = 12;
    valid.peerId = "peer";
    valid.partitionKey = "partition";
    valid.consumerId = "consumer";
    assert(EncodeAcknowledgement(valid, encoded));
    assert(!EncodeAcknowledgement(valid, encoded, encoded.size() - 1));
}

void RejectMalformedInputs() {
    ProcessingAcknowledgement original;
    original.eventId = {42};
    original.sequence = 73;
    original.peerId = "peer-A";
    original.partitionKey = "partition-A";
    original.consumerId = "consumer-A";

    std::vector<std::byte> encoded;
    assert(EncodeAcknowledgement(original, encoded));

    // Every strict prefix is a truncated frame and must be rejected.
    for (std::size_t length = 0; length < encoded.size(); ++length) {
        ProcessingAcknowledgement decoded;
        assert(!DecodeAcknowledgement(
            std::vector<std::byte>(encoded.begin(), encoded.begin() + length), decoded));
    }

    auto trailing = encoded;
    trailing.push_back(std::byte{0});
    ProcessingAcknowledgement decoded;
    assert(!DecodeAcknowledgement(trailing, decoded));

    auto badMagic = encoded;
    badMagic[0] ^= std::byte{0x01};
    assert(!DecodeAcknowledgement(badMagic, decoded));

    auto badVersion = encoded;
    badVersion[4] = std::byte{0x02};
    assert(!DecodeAcknowledgement(badVersion, decoded));

    auto badKind = encoded;
    badKind[22] = std::byte{0x7f};
    assert(!DecodeAcknowledgement(badKind, decoded));

    assert(!DecodeAcknowledgement(encoded, decoded, encoded.size() - 1));
}

void RejectInvalidSemanticValues() {
    ProcessingAcknowledgement value;
    value.eventId = {1};
    value.sequence = 1;
    value.peerId = "peer";
    value.consumerId = "consumer";

    std::vector<std::byte> encoded;
    assert(EncodeAcknowledgement(value, encoded));

    value.eventId = {0};
    assert(!EncodeAcknowledgement(value, encoded));
    value.eventId = {1};
    value.sequence = 0;
    assert(!EncodeAcknowledgement(value, encoded));
    value.sequence = 1;
    value.peerId.clear();
    assert(!EncodeAcknowledgement(value, encoded));
    value.peerId = "peer";
    value.consumerId.clear();
    assert(!EncodeAcknowledgement(value, encoded));

    value.consumerId = "consumer";
    value.kind = static_cast<AcknowledgementKind>(0xff);
    assert(!EncodeAcknowledgement(value, encoded));
}
} // namespace

int main() {
    RoundTripProperty();
    BoundaryAndSizeProperties();
    RejectMalformedInputs();
    RejectInvalidSemanticValues();
    return 0;
}
