#include <GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

using namespace GPlatform::Events::Distributed;

int main() {
    using Clock = std::chrono::system_clock;
    const auto now = Clock::now();
    OpenSslSecurityProvider provider;
    OpenSslSecurityProvider::Key keyA{}, keyB{};
    for (std::size_t i = 0; i < keyA.size(); ++i) {
        keyA[i] = static_cast<std::byte>(i + 1);
        keyB[i] = static_cast<std::byte>(0xa0u + static_cast<unsigned>(i));
    }

    OpenSslSecurityProvider::PeerKey credentialA;
    credentialA.keyId = "key-a";
    credentialA.key = keyA;
    credentialA.notBefore = now - std::chrono::minutes(1);
    credentialA.notAfter = now + std::chrono::hours(1);
    credentialA.allowedTopics = {"events.alpha"};
    std::string error;
    assert(provider.InstallPeerKey("node-a", credentialA, true, error));

    std::array<std::byte, 16> nonce{};
    nonce[0] = std::byte{0x11};
    std::vector<std::byte> proof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-a", keyA, now, nonce, proof));
    assert(provider.Authenticate("node-a", proof));
    assert(!provider.Authenticate("node-a", proof)); // proof replay is rejected
    assert(provider.Authorize("node-a", "events.alpha"));
    assert(!provider.Authorize("node-a", "events.admin"));

    const std::vector<std::byte> plaintext{
        std::byte{0x47}, std::byte{0x50}, std::byte{0x4c},
        std::byte{0x41}, std::byte{0x54}, std::byte{0x46}, std::byte{0x4f}, std::byte{0x52},
        std::byte{0x4d}};
    std::vector<std::byte> encrypted;
    assert(provider.ProtectFrame("node-a", "events.alpha", {}, plaintext, encrypted, error));
    assert(encrypted != plaintext);
    std::vector<std::byte> decrypted;
    assert(provider.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));
    assert(decrypted == plaintext);

    auto tampered = encrypted;
    tampered.back() ^= std::byte{0x01};
    assert(!provider.UnprotectFrame("node-a", "events.alpha", {}, tampered, decrypted, error));
    assert(!provider.UnprotectFrame("node-a", "events.admin", {}, encrypted, decrypted, error));

    // Rotation: new frames use key-b, while key-a remains valid for in-flight
    // and persisted frames until its validity window ends.
    auto credentialB = credentialA;
    credentialB.keyId = "key-b";
    credentialB.key = keyB;
    assert(provider.InstallPeerKey("node-a", credentialB, true, error));
    assert(provider.UnprotectFrame("node-a", "events.alpha", {}, encrypted, decrypted, error));
    assert(decrypted == plaintext);
    std::array<std::byte, 16> nonceB{};
    nonceB[0] = std::byte{0x22};
    std::vector<std::byte> proofB;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "node-a", "key-b", keyB, now, nonceB, proofB));
    assert(provider.Authenticate("node-a", proofB));
    std::vector<std::byte> encryptedB;
    assert(provider.ProtectFrame("node-a", "events.alpha", {}, plaintext, encryptedB, error));
    assert(provider.UnprotectFrame("node-a", "events.alpha", {}, encryptedB, decrypted, error));

    // Expired credentials and explicit revocation fail closed.
    OpenSslSecurityProvider expiredProvider;
    auto expired = credentialA;
    expired.keyId = "expired";
    expired.notAfter = now - std::chrono::seconds(1);
    assert(expiredProvider.InstallPeerKey("expired-peer", expired, true, error));
    std::array<std::byte, 16> expiredNonce{};
    std::vector<std::byte> expiredProof;
    assert(OpenSslSecurityProvider::CreateAuthenticationProof(
        "expired-peer", "expired", keyA, now, expiredNonce, expiredProof));
    assert(!expiredProvider.Authenticate("expired-peer", expiredProof));

    assert(provider.RevokePeer("node-a"));
    assert(!provider.Authorize("node-a", "events.alpha"));
    assert(!provider.UnprotectFrame("node-a", "events.alpha", {}, encryptedB, decrypted, error));
    assert(!provider.Authenticate("node-a", proofB));
    return 0;
}
