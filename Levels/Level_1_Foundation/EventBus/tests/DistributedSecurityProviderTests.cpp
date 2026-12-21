#include <GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp>
#include <GPlatform/Events/Distributed/DistributedEventNode.hpp>

#include <cassert>
#include <chrono>
#include <memory>
#include <cstddef>
#include <string>
#include <vector>
#include <utility>

using namespace GPlatform::Events::Distributed;

namespace {
class MemoryTransport final : public Transport {
public:
    bool Send(std::span<const std::byte> frame, std::string&) override {
        sent.assign(frame.begin(), frame.end());
        return true;
    }
    bool Receive(std::vector<std::byte>& frame, std::string&) override {
        frame = inbound;
        return !frame.empty();
    }
    void Close() noexcept override { closed = true; }
    std::vector<std::byte> sent;
    std::vector<std::byte> inbound;
    bool closed = false;
};

OpenSslSecurityProvider::PeerKey MakeCredential(
    std::string id, const OpenSslSecurityProvider::Key& key,
    std::chrono::system_clock::time_point now) {
    OpenSslSecurityProvider::PeerKey credential;
    credential.keyId = std::move(id);
    credential.key = key;
    credential.notBefore = now - std::chrono::minutes(1);
    credential.notAfter = now + std::chrono::hours(1);
    credential.allowedTopics = {"events.alpha"};
    return credential;
}
}

int main() {
    using Clock = std::chrono::system_clock;
    const auto now = Clock::now();
    OpenSslSecurityProvider sender("node-a");
    OpenSslSecurityProvider receiver("node-b");
    OpenSslSecurityProvider::Key keyA{}, keyB{};
    assert(OpenSslSecurityProvider::GenerateKey(keyA));
    assert(OpenSslSecurityProvider::GenerateKey(keyB));

    std::string error;
    auto credentialA = MakeCredential("key-a", keyA, now);
    assert(sender.InstallPeerKey("node-b", credentialA, true, error));
    assert(receiver.InstallPeerKey("node-a", credentialA, true, error));
    assert(sender.ProvidesEmbeddedAuthentication());
    assert(receiver.Authorize("node-a", "events.alpha"));
    assert(!receiver.Authorize("node-a", "events.admin"));

    const std::vector<std::byte> plaintext{
        std::byte{0x47}, std::byte{0x50}, std::byte{0x4c},
        std::byte{0x41}, std::byte{0x54}, std::byte{0x46}, std::byte{0x4f}, std::byte{0x52},
        std::byte{0x4d}};
    std::vector<std::byte> proof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-a", keyA, now, proof));
    assert(sender.AuthenticateOutbound("node-b", proof));
    assert(!sender.AuthenticateOutbound("node-b", {}));
    std::vector<std::byte> encrypted;
    assert(sender.ProtectFrame("node-b", "events.alpha", proof, plaintext, encrypted, error));
    assert(encrypted != plaintext);
    auto forgedProof = proof;
    forgedProof.back() ^= std::byte{0x01};
    assert(!receiver.Authenticate("node-a", forgedProof));

    // Authentication is carried inside the encrypted envelope. The receiver
    // validates it only after the GCM tag succeeds, so corrupted ciphertext
    // cannot consume a legitimate one-time proof.
    auto tampered = encrypted;
    tampered.back() ^= std::byte{0x01};
    std::vector<std::byte> decrypted;
    assert(!receiver.UnprotectFrame("node-a", "events.alpha", {}, tampered, decrypted, error));
    assert(receiver.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));
    assert(decrypted == plaintext);
    assert(!receiver.UnprotectFrame("node-a", "events.admin", {}, encrypted, decrypted, error));
    assert(!receiver.UnprotectFrame("different-peer", "events.alpha", {}, encrypted, decrypted, error));

    OpenSslSecurityProvider wrongDestination("node-c");
    assert(wrongDestination.InstallPeerKey("node-a", credentialA, true, error));
    assert(!wrongDestination.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));

    // The same proof cannot authenticate a second delivery.
    assert(!receiver.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));

    // Rotation: install a new key on both endpoints before activating it.
    // The old key remains accepted for in-flight frames until it expires.
    auto credentialB = MakeCredential("key-b", keyB, now);
    assert(sender.InstallPeerKey("node-b", credentialB, true, error));
    assert(receiver.InstallPeerKey("node-a", credentialB, true, error));
    assert(!sender.RetirePeerKey("node-b", "key-b"));
    assert(!receiver.RetirePeerKey("node-a", "key-b"));
    std::vector<std::byte> proofB;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-b", keyB, now, proofB));
    assert(sender.AuthenticateOutbound("node-b", proofB));
    std::vector<std::byte> encryptedB;
    assert(sender.ProtectFrame("node-b", "events.alpha", proofB, plaintext, encryptedB, error));
    assert(receiver.UnprotectFrame("node-a", "events.alpha", {}, encryptedB, decrypted, error));
    assert(decrypted == plaintext);

    std::vector<std::byte> proofForRetiringKey;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-a", keyA, Clock::now(), proofForRetiringKey));
    assert(sender.AuthenticateOutbound("node-b", proofForRetiringKey));
    std::vector<std::byte> encryptedWithRetiringProof;
    assert(sender.ProtectFrame("node-b", "events.alpha", proofForRetiringKey,
                               plaintext, encryptedWithRetiringProof, error));
    assert(receiver.UnprotectFrame("node-a", "events.alpha", {},
                                   encryptedWithRetiringProof, decrypted, error));
    assert(decrypted == plaintext);

    // Exercise the complete Node path: the proof travels inside the encrypted
    // envelope and the receiver authenticates it before protocol decoding.
    auto senderTransport = std::make_shared<MemoryTransport>();
    auto receiverTransport = std::make_shared<MemoryTransport>();
    Node senderNode(Config{}, senderTransport, std::shared_ptr<SecurityProvider>(&sender, [](SecurityProvider*) {}));
    Node receiverNode(Config{}, receiverTransport, std::shared_ptr<SecurityProvider>(&receiver, [](SecurityProvider*) {}));
    FrameHeader header;
    header.sequence = 1;
    std::vector<std::byte> protocolFrame;
    assert(EncodeFrame(header, plaintext, protocolFrame, Config{}.maxFrameBytes));
    std::vector<std::byte> nodeProof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-b", keyB, Clock::now(), nodeProof));
    assert(senderNode.Send("node-b", "events.alpha", nodeProof, protocolFrame, error));
    receiverTransport->inbound = senderTransport->sent;
    std::vector<std::byte> nodePayload;
    FrameHeader receivedHeader;
    assert(receiverNode.Receive("node-a", "events.alpha", {}, nodePayload, error, &receivedHeader));
    assert(nodePayload == plaintext && receivedHeader.sequence == 1);
    receiverTransport->inbound = senderTransport->sent;
    assert(!receiverNode.Receive("node-a", "events.alpha", {}, nodePayload, error));

    std::vector<std::byte> staleProof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-b", keyB, Clock::now() - std::chrono::minutes(5), staleProof));
    assert(!receiver.Authenticate("node-a", staleProof));

    assert(sender.RetirePeerKey("node-b", "key-a"));
    assert(receiver.RetirePeerKey("node-a", "key-a"));
    assert(!receiver.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));

    // Expired credentials and explicit revocation fail closed.
    OpenSslSecurityProvider expiredProvider("expired-peer");
    auto expired = MakeCredential("expired", keyA, now);
    expired.notAfter = now - std::chrono::seconds(1);
    assert(expiredProvider.InstallPeerKey("expired-peer", expired, true, error));
    std::vector<std::byte> expiredProof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "expired-peer", "expired", keyA, now, expiredProof));
    assert(!expiredProvider.Authenticate("expired-peer", expiredProof));
    std::vector<std::byte> expiredCiphertext;
    assert(!expiredProvider.ProtectFrame("expired-peer", "events.alpha", expiredProof,
                                         plaintext, expiredCiphertext, error));

    assert(sender.RevokePeer("node-b"));
    assert(receiver.RevokePeer("node-a"));
    assert(!receiver.Authorize("node-a", "events.alpha"));
    assert(!sender.Authorize("node-b", "events.alpha"));
    assert(!receiver.UnprotectFrame("node-a", "events.alpha", {}, encryptedB, decrypted, error));
    std::vector<std::byte> revokedProof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-b", keyB, Clock::now(), revokedProof));
    assert(!sender.AuthenticateOutbound("node-b", revokedProof));
    assert(!senderNode.Send("node-b", "events.alpha", revokedProof, protocolFrame, error));
    return 0;
}
