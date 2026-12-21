#pragma once

#include "DistributedEventSecurity.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>\n#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace GPlatform::Events::Distributed {

// OpenSSL-backed authenticated encryption for distributed event frames.
// Authentication proofs are single-use, time-bounded HMAC-SHA-256 tokens.
// Frames use AES-256-GCM with peer and topic bound as associated data.
class OpenSslSecurityProvider final : public SecurityProvider {
public:
    using Key = std::array<std::byte, 32>;

    struct PeerKey {
        std::string keyId;
        Key key{};
        std::chrono::system_clock::time_point notBefore{};
        std::chrono::system_clock::time_point notAfter{
            std::chrono::system_clock::time_point::max()};
        std::vector<std::string> allowedTopics;
    };

    explicit OpenSslSecurityProvider(
        std::chrono::seconds authenticationClockSkew = std::chrono::seconds{30});
    ~OpenSslSecurityProvider() override;

    OpenSslSecurityProvider(const OpenSslSecurityProvider&) = delete;
    OpenSslSecurityProvider& operator=(const OpenSslSecurityProvider&) = delete;

    // Installs or rotates a peer key. Activating a new key leaves older,
    // unexpired keys available for inbound verification during a rotation window.
    bool InstallPeerKey(std::string peer, PeerKey key, bool makeActive, std::string& error);
    bool RevokePeer(std::string_view peer);
    bool SetPeerAuthorization(std::string_view peer, std::vector<std::string> allowedTopics);

    bool Authenticate(std::string_view peer, std::span<const std::byte> proof) override;
    bool Authorize(std::string_view peer, std::string_view topic) override;
    bool ProtectFrame(std::string_view peer, std::string_view topic,
                      std::span<const std::byte> proof,
                      std::span<const std::byte> frame,
                      std::vector<std::byte>& protectedFrame,
                      std::string& error) override;
    bool VerifyFrame(std::string_view peer, std::string_view topic,
                     std::span<const std::byte> proof,
                     std::span<const std::byte> frame,
                     std::string& error) override;
    bool UnprotectFrame(std::string_view peer, std::string_view topic,
                        std::span<const std::byte> proof,
                        std::span<const std::byte> protectedFrame,
                        std::vector<std::byte>& frame,
                        std::string& error) override;

    static bool GenerateKey(Key& key) noexcept;
    static bool CreateAuthenticationProof(
        std::string_view peer, std::string_view keyId, const Key& key,
        std::chrono::system_clock::time_point issuedAt,
        std::vector<std::byte>& proof);

    // Creates a proof for a peer credential. A fresh proof must be generated
    // for every authenticated operation; proofs are rejected on replay.
    static bool CreateAuthenticationProof(
        std::string_view peer, std::string_view keyId, const Key& key,
        std::chrono::system_clock::time_point issuedAt,
        std::span<const std::byte, 16> nonce,
        std::vector<std::byte>& proof);

private:
    struct KeyRecord {
        PeerKey credential;
        bool revoked = false;
    };
    struct PeerRecord {
        std::map<std::string, KeyRecord, std::less<>> keys;
        std::string activeKeyId;
        std::vector<std::string> allowedTopics;
        bool revoked = false;
    };

    bool FindUsableKeyLocked(std::string_view peer, std::string_view keyId,
                             std::chrono::system_clock::time_point now,
                             PeerKey& result) const;
    static std::vector<std::byte> FrameAssociatedData(
        std::string_view peer, std::string_view topic,
        std::span<const std::byte> envelopeHeader);

    const std::chrono::seconds clockSkew_;
    mutable std::mutex mutex_;
    std::map<std::string, PeerRecord, std::less<>> peers_;
    std::map<std::string, std::chrono::system_clock::time_point, std::less<>> usedProofs_;
};

} // namespace GPlatform::Events::Distributed
