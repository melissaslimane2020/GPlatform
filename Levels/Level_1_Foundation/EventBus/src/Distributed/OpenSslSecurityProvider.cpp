#include "GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/core_names.h>
#include <openssl/params.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace GPlatform::Events::Distributed {
namespace {
constexpr std::byte EnvelopeMagic[]{std::byte{'G'}, std::byte{'P'}, std::byte{'E'}, std::byte{'1'}};
constexpr std::size_t NonceBytes = 12;
constexpr std::size_t TagBytes = 16;
constexpr std::size_t MacBytes = 32;
constexpr std::size_t ProofNonceBytes = 16;
constexpr std::size_t MaxProofBytes = 512;
constexpr std::size_t MaxRememberedProofs = 8192;

struct KeyWiper {
    std::byte* data;
    std::size_t size;
    ~KeyWiper() { OPENSSL_cleanse(data, size); }
};

void AppendU64(std::vector<std::byte>& out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        out.push_back(static_cast<std::byte>((value >> (i * 8)) & 0xffu));
}
std::uint64_t ReadU64(std::span<const std::byte> bytes, std::size_t offset) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(bytes[offset + i])) << (i * 8);
    return value;
}
struct ParsedProof {
    std::string_view identity;
    std::string_view keyId;
    std::uint64_t issuedSeconds = 0;
    std::span<const std::byte> prefix;
    std::span<const std::byte> mac;
};
bool IsValidKeyId(std::string_view value) {
    return !value.empty() && value.size() <= 64 &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        });
}
bool ParseProof(std::span<const std::byte> proof, ParsedProof& parsed) {
    if (proof.size() < 1 + 1 + 1 + 1 + 1 + 8 + ProofNonceBytes + MacBytes ||
        proof[0] != std::byte{1}) return false;
    const auto identityLength = std::to_integer<unsigned char>(proof[1]);
    if (identityLength == 0) return false;
    const std::size_t keyLengthOffset = 2u + identityLength;
    if (keyLengthOffset >= proof.size()) return false;
    const auto keyLength = std::to_integer<unsigned char>(proof[keyLengthOffset]);
    if (keyLength == 0 || keyLength > 64) return false;
    const std::size_t timestampOffset = keyLengthOffset + 1u + keyLength;
    const std::size_t prefixLength = timestampOffset + 8u + ProofNonceBytes;
    if (proof.size() != prefixLength + MacBytes) return false;
    parsed.identity = std::string_view(
        reinterpret_cast<const char*>(proof.data() + 2), identityLength);
    parsed.keyId = std::string_view(
        reinterpret_cast<const char*>(proof.data() + keyLengthOffset + 1), keyLength);
    if (!IsValidKeyId(parsed.keyId)) return false;
    parsed.issuedSeconds = ReadU64(proof, timestampOffset);
    parsed.prefix = proof.first(prefixLength);
    parsed.mac = proof.subspan(prefixLength, MacBytes);
    return true;
}
std::vector<std::byte> ProofMacInput(std::string_view peer, std::span<const std::byte> prefix) {
    std::vector<std::byte> input;
    input.reserve(2 + peer.size() + prefix.size());
    input.push_back(static_cast<std::byte>((peer.size() >> 8) & 0xffu));
    input.push_back(static_cast<std::byte>(peer.size() & 0xffu));
    for (unsigned char c : peer) input.push_back(static_cast<std::byte>(c));
    input.insert(input.end(), prefix.begin(), prefix.end());
    return input;
}
bool HmacSha256(const OpenSslSecurityProvider::Key& key,
                std::span<const std::byte> input,
                std::array<unsigned char, MacBytes>& output) {
    EVP_MAC* rawMac = EVP_MAC_fetch(nullptr, "HMAC", nullptr);
    if (!rawMac) return false;
    std::unique_ptr<EVP_MAC, decltype(&EVP_MAC_free)> mac(rawMac, EVP_MAC_free);
    EVP_MAC_CTX* rawContext = EVP_MAC_CTX_new(mac.get());
    if (!rawContext) return false;
    std::unique_ptr<EVP_MAC_CTX, decltype(&EVP_MAC_CTX_free)> context(rawContext, EVP_MAC_CTX_free);
    char digestName[] = "SHA256";
    OSSL_PARAM parameters[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, digestName, 0),
        OSSL_PARAM_construct_end()
    };
    std::size_t outputLength = 0;
    return EVP_MAC_init(context.get(),
                        reinterpret_cast<const unsigned char*>(key.data()), key.size(),
                        parameters) == 1 &&
           EVP_MAC_update(context.get(),
                          reinterpret_cast<const unsigned char*>(input.data()), input.size()) == 1 &&
           EVP_MAC_final(context.get(), output.data(), &outputLength, output.size()) == 1 &&
           outputLength == output.size();
}
} // namespace

OpenSslSecurityProvider::OpenSslSecurityProvider(std::string localIdentity, std::chrono::seconds skew)
    : localIdentity_(std::move(localIdentity)), clockSkew_(skew) {
    if (localIdentity_.empty() || localIdentity_.size() > 255)
        throw std::invalid_argument("OpenSSL security provider requires a local peer identity of 1..255 bytes");
    if (skew < std::chrono::seconds::zero() || skew > std::chrono::minutes(5))
        throw std::invalid_argument("Authentication clock skew must be between 0 and 5 minutes");
}

OpenSslSecurityProvider::~OpenSslSecurityProvider() {
    std::scoped_lock lock(mutex_);
    for (auto& [peer, record] : peers_) {
        (void)peer;
        for (auto& [id, key] : record.keys) {
            (void)id;
            OPENSSL_cleanse(key.credential.key.data(), key.credential.key.size());
        }
    }
}

bool OpenSslSecurityProvider::InstallPeerKey(std::string peer, PeerKey key,
                                              bool makeActive, std::string& error) {
    KeyWiper inputKey{key.key.data(), key.key.size()};
    if (peer.empty() || peer.size() > 255 || !IsValidKeyId(key.keyId) ||
        std::all_of(key.key.begin(), key.key.end(),
                    [](std::byte value) { return value == std::byte{0}; }) ||
        key.notAfter <= key.notBefore || key.allowedTopics.empty() ||
        std::any_of(key.allowedTopics.begin(), key.allowedTopics.end(),
                    [](const auto& topic) { return topic.empty() || topic.size() > 256; })) {
        error = "Invalid peer credential, validity interval, or topic policy";
        return false;
    }
    std::scoped_lock lock(mutex_);
    const auto existingPeer = peers_.find(peer);
    if (existingPeer != peers_.end() && existingPeer->second.keys.contains(key.keyId)) {
        error = "Key IDs are immutable; install a rotated key with a new unique ID";
        return false;
    }
    auto& record = peers_[std::move(peer)];
    record.revoked = false;
    record.allowedTopics = key.allowedTopics;
    const auto keyId = key.keyId;
    record.keys.emplace(keyId, KeyRecord{std::move(key), false});
    if (makeActive) record.activeKeyId = keyId;
    error.clear();
    return true;
}

bool OpenSslSecurityProvider::RetirePeerKey(std::string_view peer, std::string_view keyId) {
    std::scoped_lock lock(mutex_);
    auto found = peers_.find(peer);
    if (found == peers_.end() || found->second.revoked ||
        found->second.activeKeyId == keyId) return false;
    auto key = found->second.keys.find(keyId);
    if (key == found->second.keys.end()) return false;
    OPENSSL_cleanse(key->second.credential.key.data(), key->second.credential.key.size());
    found->second.keys.erase(key);
    return true;
}

bool OpenSslSecurityProvider::RevokePeer(std::string_view peer) {
    std::scoped_lock lock(mutex_);
    auto found = peers_.find(peer);
    if (found == peers_.end()) return false;
    found->second.revoked = true;
    for (auto& [id, key] : found->second.keys) {
        (void)id;
        key.revoked = true;
        OPENSSL_cleanse(key.credential.key.data(), key.credential.key.size());
    }
    found->second.activeKeyId.clear();
    return true;
}

bool OpenSslSecurityProvider::SetPeerAuthorization(
    std::string_view peer, std::vector<std::string> topics) {
    if (topics.empty() || std::any_of(topics.begin(), topics.end(),
        [](const auto& topic) { return topic.empty() || topic.size() > 256; })) return false;
    std::scoped_lock lock(mutex_);
    auto found = peers_.find(peer);
    if (found == peers_.end() || found->second.revoked) return false;
    found->second.allowedTopics = std::move(topics);
    return true;
}

bool OpenSslSecurityProvider::FindUsableKeyLocked(
    std::string_view peer, std::string_view keyId,
    std::chrono::system_clock::time_point now, PeerKey& result) const {
    auto p = peers_.find(peer);
    if (p == peers_.end() || p->second.revoked) return false;
    auto k = p->second.keys.find(keyId);
    if (k == p->second.keys.end() || k->second.revoked ||
        now < k->second.credential.notBefore || now >= k->second.credential.notAfter) return false;
    result = k->second.credential;
    return true;
}

bool OpenSslSecurityProvider::GenerateKey(Key& key) noexcept {
    if (RAND_bytes(reinterpret_cast<unsigned char*>(key.data()),
                   static_cast<int>(key.size())) == 1) return true;
    OPENSSL_cleanse(key.data(), key.size());
    return false;
}

bool OpenSslSecurityProvider::CreateAuthenticationProof(
    std::string_view identity, std::string_view keyId, const Key& key,
    std::chrono::system_clock::time_point issuedAt, std::vector<std::byte>& proof) {
    proof.clear();
    if (identity.empty() || identity.size() > 255 || !IsValidKeyId(keyId)) return false;
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
        issuedAt.time_since_epoch()).count();
    if (seconds < 0) return false;
    std::array<std::byte, ProofNonceBytes> nonce{};
    if (RAND_bytes(reinterpret_cast<unsigned char*>(nonce.data()),
                   static_cast<int>(nonce.size())) != 1) return false;
    std::vector<std::byte> prefix;
    prefix.reserve(1 + 1 + identity.size() + 1 + keyId.size() + 8 + nonce.size());
    prefix.push_back(std::byte{1});
    prefix.push_back(static_cast<std::byte>(identity.size()));
    for (unsigned char c : identity) prefix.push_back(static_cast<std::byte>(c));
    prefix.push_back(static_cast<std::byte>(keyId.size()));
    for (unsigned char c : keyId) prefix.push_back(static_cast<std::byte>(c));
    AppendU64(prefix, static_cast<std::uint64_t>(seconds));
    prefix.insert(prefix.end(), nonce.begin(), nonce.end());
    const auto input = ProofMacInput(identity, prefix);
    std::array<unsigned char, MacBytes> mac{};
    if (!HmacSha256(key, input, mac)) { OPENSSL_cleanse(mac.data(), mac.size()); return false; }
    proof = std::move(prefix);
    for (auto value : mac) proof.push_back(static_cast<std::byte>(value));
    OPENSSL_cleanse(mac.data(), mac.size());
    return true;
}

bool OpenSslSecurityProvider::AuthenticateOutbound(
    std::string_view destination, std::span<const std::byte> proof) {
    ParsedProof parsed;
    if (destination.empty() || destination.size() > 255 ||
        !ParseProof(proof, parsed) || parsed.identity != localIdentity_) return false;
    const auto maximumSeconds = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::time_point::max().time_since_epoch()).count();
    if (maximumSeconds <= clockSkew_.count() ||
        parsed.issuedSeconds > static_cast<std::uint64_t>(maximumSeconds - clockSkew_.count())) return false;
    const auto issued = std::chrono::system_clock::time_point{
        std::chrono::seconds(static_cast<std::int64_t>(parsed.issuedSeconds))};
    const auto now = std::chrono::system_clock::now();
    if (issued > now + clockSkew_ || issued + clockSkew_ < now) return false;

    PeerKey credential;
    KeyWiper credentialKey{credential.key.data(), credential.key.size()};
    {
        std::scoped_lock lock(mutex_);
        if (!FindUsableKeyLocked(destination, parsed.keyId, now, credential)) return false;
    }
    const auto input = ProofMacInput(localIdentity_, parsed.prefix);
    std::array<unsigned char, MacBytes> expected{};
    if (!HmacSha256(credential.key, input, expected)) {
        OPENSSL_cleanse(expected.data(), expected.size());
        return false;
    }
    const bool valid = CRYPTO_memcmp(expected.data(), parsed.mac.data(), MacBytes) == 0;
    OPENSSL_cleanse(expected.data(), expected.size());
    if (!valid) return false;

    std::string replayKey;
    replayKey.reserve(2 + localIdentity_.size() + 1 + parsed.keyId.size() + ProofNonceBytes);
    replayKey.push_back(static_cast<char>((localIdentity_.size() >> 8) & 0xffu));
    replayKey.push_back(static_cast<char>(localIdentity_.size() & 0xffu));
    replayKey.append(localIdentity_);
    replayKey.push_back(static_cast<char>(parsed.keyId.size()));
    replayKey.append(parsed.keyId);
    const auto nonce = parsed.prefix.last(ProofNonceBytes);
    replayKey.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());

    std::scoped_lock lock(mutex_);
    PeerKey stillValid;
    KeyWiper stillValidKey{stillValid.key.data(), stillValid.key.size()};
    if (!FindUsableKeyLocked(destination, parsed.keyId, now, stillValid)) return false;
    const bool unchanged = CRYPTO_memcmp(
        stillValid.key.data(), credential.key.data(), credential.key.size()) == 0;
    if (!unchanged) return false;
    for (auto it = usedProofs_.begin(); it != usedProofs_.end();) {
        if (it->second + clockSkew_ < now) it = usedProofs_.erase(it);
        else ++it;
    }
    if (usedProofs_.contains(replayKey) || usedProofs_.size() >= MaxRememberedProofs) return false;
    usedProofs_.emplace(std::move(replayKey), issued);
    return true;
}

bool OpenSslSecurityProvider::Authenticate(std::string_view peer,
                                            std::span<const std::byte> proof) {
    ParsedProof parsed;
    if (peer.empty() || peer.size() > 255 || !ParseProof(proof, parsed) ||
        parsed.identity != peer) return false;
    const auto maximumSeconds = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::time_point::max().time_since_epoch()).count();
    if (maximumSeconds <= clockSkew_.count() ||
        parsed.issuedSeconds > static_cast<std::uint64_t>(maximumSeconds - clockSkew_.count())) return false;
    const auto issued = std::chrono::system_clock::time_point{
        std::chrono::seconds(static_cast<std::int64_t>(parsed.issuedSeconds))};
    const auto now = std::chrono::system_clock::now();
    if (issued > now + clockSkew_ || issued + clockSkew_ < now) return false;

    PeerKey credential;
    KeyWiper credentialKey{credential.key.data(), credential.key.size()};
    {
        std::scoped_lock lock(mutex_);
        if (!FindUsableKeyLocked(peer, parsed.keyId, now, credential)) return false;
    }
    const auto input = ProofMacInput(peer, parsed.prefix);
    std::array<unsigned char, MacBytes> expected{};
    if (!HmacSha256(credential.key, input, expected)) {
        OPENSSL_cleanse(expected.data(), expected.size());
        return false;
    }
    const bool valid = CRYPTO_memcmp(expected.data(), parsed.mac.data(), MacBytes) == 0;
    OPENSSL_cleanse(expected.data(), expected.size());
    if (!valid) return false;

    std::string replayKey;
    replayKey.reserve(2 + peer.size() + 1 + parsed.keyId.size() + ProofNonceBytes);
    replayKey.push_back(static_cast<char>((peer.size() >> 8) & 0xffu));
    replayKey.push_back(static_cast<char>(peer.size() & 0xffu));
    replayKey.append(peer);
    replayKey.push_back(static_cast<char>(parsed.keyId.size()));
    replayKey.append(parsed.keyId);
    const auto nonce = parsed.prefix.last(ProofNonceBytes);
    replayKey.append(reinterpret_cast<const char*>(nonce.data()), nonce.size());
    std::scoped_lock lock(mutex_);
    PeerKey stillValid;
    KeyWiper stillValidKey{stillValid.key.data(), stillValid.key.size()};
    if (!FindUsableKeyLocked(peer, parsed.keyId, now, stillValid)) return false;
    const bool unchanged = CRYPTO_memcmp(
        stillValid.key.data(), credential.key.data(), credential.key.size()) == 0;
    if (!unchanged) return false;
    for (auto it = usedProofs_.begin(); it != usedProofs_.end();) {
        if (it->second + clockSkew_ < now) it = usedProofs_.erase(it);
        else ++it;
    }
    if (usedProofs_.contains(replayKey) || usedProofs_.size() >= MaxRememberedProofs) return false;
    usedProofs_.emplace(std::move(replayKey), issued);
    return true;
}

bool OpenSslSecurityProvider::Authorize(std::string_view peer, std::string_view topic) {
    std::scoped_lock lock(mutex_);
    auto found = peers_.find(peer);
    if (peer.empty() || peer.size() > 255 || topic.empty() || topic.size() > 256 ||
        found == peers_.end() || found->second.revoked) return false;
    return std::find(found->second.allowedTopics.begin(),
                     found->second.allowedTopics.end(), topic) != found->second.allowedTopics.end();
}

std::vector<std::byte> OpenSslSecurityProvider::FrameAssociatedData(
    std::string_view sourceIdentity, std::string_view destinationIdentity,
    std::string_view topic, std::span<const std::byte> header) {
    std::vector<std::byte> aad;
    aad.reserve(sourceIdentity.size() + destinationIdentity.size() + topic.size() + header.size() + 12);
    const auto appendLength = [&aad](std::size_t length) {
        for (unsigned i = 0; i < 4; ++i)
            aad.push_back(static_cast<std::byte>((length >> (i * 8)) & 0xffu));
    };
    appendLength(sourceIdentity.size());
    for (unsigned char c : sourceIdentity) aad.push_back(static_cast<std::byte>(c));
    appendLength(destinationIdentity.size());
    for (unsigned char c : destinationIdentity) aad.push_back(static_cast<std::byte>(c));
    appendLength(topic.size());
    for (unsigned char c : topic) aad.push_back(static_cast<std::byte>(c));
    aad.insert(aad.end(), header.begin(), header.end());
    return aad;
}

bool OpenSslSecurityProvider::ProtectFrame(
    std::string_view peer, std::string_view topic, std::span<const std::byte> proof,
    std::span<const std::byte> frame, std::vector<std::byte>& output, std::string& error) {
    output.clear();
    ParsedProof parsedProof;
    if (!Authorize(peer, topic) || !ParseProof(proof, parsedProof) ||
        parsedProof.identity != localIdentity_ ||
        frame.empty() || frame.size() > 16u * 1024u * 1024u) {
        error = "Frame destination is unauthorized, sender proof is invalid, or frame size is invalid";
        return false;
    }
    PeerKey credential;
    KeyWiper credentialKey{credential.key.data(), credential.key.size()};
    std::string keyId;
    {
        std::scoped_lock lock(mutex_);
        auto p = peers_.find(peer);
        if (p == peers_.end() || p->second.revoked ||
            std::find(p->second.allowedTopics.begin(), p->second.allowedTopics.end(), topic) == p->second.allowedTopics.end() ||
            p->second.activeKeyId.empty() ||
            !FindUsableKeyLocked(peer, p->second.activeKeyId, std::chrono::system_clock::now(), credential)) {
            error = "No active, valid encryption key for peer";
            return false;
        }
        keyId = p->second.activeKeyId;
    }
    if (keyId.size() > 64) { error = "Invalid active key identifier"; return false; }

    std::vector<std::byte> header;
    header.insert(header.end(), std::begin(EnvelopeMagic), std::end(EnvelopeMagic));
    header.push_back(std::byte{1});
    header.push_back(static_cast<std::byte>(keyId.size()));
    for (unsigned char c : keyId) header.push_back(static_cast<std::byte>(c));
    header.push_back(static_cast<std::byte>(peer.size()));
    for (unsigned char c : peer) header.push_back(static_cast<std::byte>(c));
    header.push_back(static_cast<std::byte>((proof.size() >> 8) & 0xffu));
    header.push_back(static_cast<std::byte>(proof.size() & 0xffu));
    header.insert(header.end(), proof.begin(), proof.end());
    std::array<unsigned char, NonceBytes> nonce{};
    if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1) {
        OPENSSL_cleanse(credential.key.data(), credential.key.size());
        error = "OpenSSL could not generate a frame nonce";
        return false;
    }
    for (auto value : nonce) header.push_back(static_cast<std::byte>(value));
    const auto aad = FrameAssociatedData(localIdentity_, peer, topic, header);
    EVP_CIPHER_CTX* raw = EVP_CIPHER_CTX_new();
    if (!raw) { OPENSSL_cleanse(credential.key.data(), credential.key.size()); error = "OpenSSL cipher context allocation failed"; return false; }
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(raw, EVP_CIPHER_CTX_free);
    std::vector<std::byte> ciphertext(frame.size() + 16);
    int written = 0, finalWritten = 0;
    std::array<unsigned char, TagBytes> tag{};
    const bool ok =
        EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(nonce.size()), nullptr) == 1 &&
        EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr,
            reinterpret_cast<const unsigned char*>(credential.key.data()), nonce.data()) == 1 &&
        EVP_EncryptUpdate(ctx.get(), nullptr, &written,
            reinterpret_cast<const unsigned char*>(aad.data()), static_cast<int>(aad.size())) == 1 &&
        EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(ciphertext.data()), &written,
            reinterpret_cast<const unsigned char*>(frame.data()), static_cast<int>(frame.size())) == 1 &&
        EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(ciphertext.data()) + written, &finalWritten) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag.size()), tag.data()) == 1;
    OPENSSL_cleanse(credential.key.data(), credential.key.size());
    if (!ok) { error = "AES-256-GCM frame encryption failed"; return false; }
    ciphertext.resize(static_cast<std::size_t>(written + finalWritten));
    output = std::move(header);
    output.insert(output.end(), ciphertext.begin(), ciphertext.end());
    for (auto value : tag) output.push_back(static_cast<std::byte>(value));
    PeerKey currentKey;
    KeyWiper currentKeyWiper{currentKey.key.data(), currentKey.key.size()};
    {
        std::scoped_lock lock(mutex_);
        auto currentPeer = peers_.find(peer);
        if (currentPeer == peers_.end() || currentPeer->second.revoked ||
            std::find(currentPeer->second.allowedTopics.begin(), currentPeer->second.allowedTopics.end(), topic) == currentPeer->second.allowedTopics.end() ||
            !FindUsableKeyLocked(peer, keyId, std::chrono::system_clock::now(), currentKey)) {
            output.clear();
            error = "Peer key or destination authorization changed during frame protection";
            return false;
        }
    }
    error.clear();
    return true;
}

bool OpenSslSecurityProvider::UnprotectFrame(
    std::string_view peer, std::string_view topic, std::span<const std::byte>,
    std::span<const std::byte> input, std::vector<std::byte>& frame, std::string& error) {
    frame.clear();
    constexpr std::size_t fixedPrefix = 4 + 1 + 1 + 1 + 2;
    if (input.size() < fixedPrefix + 1 + 1 + NonceBytes + TagBytes ||
        input.size() > 16u * 1024u * 1024u + MaxProofBytes + 384u ||
        !std::equal(std::begin(EnvelopeMagic), std::end(EnvelopeMagic), input.begin()) ||
        input[4] != std::byte{1}) {
        error = "Invalid encrypted frame envelope";
        return false;
    }
    const auto keyLength = std::to_integer<unsigned char>(input[5]);
    if (keyLength == 0 || keyLength > 64 || input.size() < 7u + keyLength + 1u + 2u + NonceBytes + TagBytes) {
        error = "Encrypted frame key identifier length is invalid";
        return false;
    }
    const auto destinationLengthOffset = 6u + keyLength;
    const auto destinationLength = std::to_integer<unsigned char>(input[destinationLengthOffset]);
    if (destinationLength == 0 || destinationLength > 255 ||
        input.size() < destinationLengthOffset + 1u + destinationLength + 2u + NonceBytes + TagBytes) {
        error = "Encrypted frame destination identity length is invalid";
        return false;
    }
    const auto destinationOffset = destinationLengthOffset + 1u;
    const std::string destinationIdentity(
        reinterpret_cast<const char*>(input.data() + destinationOffset), destinationLength);
    const auto proofLengthOffset = destinationOffset + destinationLength;
    const auto proofLength = (static_cast<std::size_t>(std::to_integer<unsigned char>(input[proofLengthOffset])) << 8) |
        static_cast<std::size_t>(std::to_integer<unsigned char>(input[proofLengthOffset + 1]));
    if (proofLength == 0 || proofLength > MaxProofBytes) {
        error = "Embedded authentication proof length is invalid";
        return false;
    }
    const auto proofOffset = proofLengthOffset + 2;
    const auto nonceOffset = proofOffset + proofLength;
    const auto headerLength = nonceOffset + NonceBytes;
    if (input.size() <= headerLength + TagBytes) {
        error = "Encrypted frame envelope is truncated";
        return false;
    }
    const std::string keyId(reinterpret_cast<const char*>(input.data() + 6), keyLength);
    const auto embeddedProof = input.subspan(proofOffset, proofLength);
    ParsedProof parsedProof;
    if (!IsValidKeyId(keyId) || destinationIdentity != localIdentity_ ||
        !ParseProof(embeddedProof, parsedProof) || parsedProof.identity != peer ||
        !Authorize(peer, topic)) {
        error = "Encrypted frame peer or destination is unauthorized";
        return false;
    }
    PeerKey credential;
    KeyWiper credentialKey{credential.key.data(), credential.key.size()};
    {
        std::scoped_lock lock(mutex_);
        auto peerRecord = peers_.find(peer);
        if (peerRecord == peers_.end() || peerRecord->second.revoked ||
            std::find(peerRecord->second.allowedTopics.begin(), peerRecord->second.allowedTopics.end(), topic) == peerRecord->second.allowedTopics.end() ||
            !FindUsableKeyLocked(peer, keyId, std::chrono::system_clock::now(), credential)) {
            error = "Frame key is expired, revoked, or unknown";
            return false;
        }
    }
    const auto ciphertextOffset = headerLength;
    const auto ciphertextSize = input.size() - headerLength - TagBytes;
    const auto aad = FrameAssociatedData(peer, destinationIdentity, topic, input.first(headerLength));
    EVP_CIPHER_CTX* raw = EVP_CIPHER_CTX_new();
    if (!raw) { OPENSSL_cleanse(credential.key.data(), credential.key.size()); error = "OpenSSL cipher context allocation failed"; return false; }
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(raw, EVP_CIPHER_CTX_free);
    std::vector<std::byte> plaintext(ciphertextSize);
    int written = 0, finalWritten = 0;
    const auto* nonce = reinterpret_cast<const unsigned char*>(input.data() + nonceOffset);
    const auto* tag = reinterpret_cast<const unsigned char*>(input.data() + input.size() - TagBytes);
    const bool initialized =
        EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(NonceBytes), nullptr) == 1 &&
        EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr,
            reinterpret_cast<const unsigned char*>(credential.key.data()), nonce) == 1 &&
        EVP_DecryptUpdate(ctx.get(), nullptr, &written,
            reinterpret_cast<const unsigned char*>(aad.data()), static_cast<int>(aad.size())) == 1 &&
        EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char*>(plaintext.data()), &written,
            reinterpret_cast<const unsigned char*>(input.data() + ciphertextOffset),
            static_cast<int>(ciphertextSize)) == 1 &&
        EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, static_cast<int>(TagBytes),
            const_cast<unsigned char*>(tag)) == 1;
    const bool authenticated = initialized &&
        EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char*>(plaintext.data()) + written, &finalWritten) == 1;
    OPENSSL_cleanse(credential.key.data(), credential.key.size());
    if (!authenticated) {
        OPENSSL_cleanse(plaintext.data(), plaintext.size());
        error = "Encrypted frame authentication failed";
        return false;
    }
    plaintext.resize(static_cast<std::size_t>(written + finalWritten));
    PeerKey currentKey;
    KeyWiper currentKeyWiper{currentKey.key.data(), currentKey.key.size()};
    {
        std::scoped_lock lock(mutex_);
        auto currentPeer = peers_.find(peer);
        if (currentPeer == peers_.end() || currentPeer->second.revoked ||
            std::find(currentPeer->second.allowedTopics.begin(), currentPeer->second.allowedTopics.end(), topic) == currentPeer->second.allowedTopics.end() ||
            !FindUsableKeyLocked(peer, keyId, std::chrono::system_clock::now(), currentKey)) {
            OPENSSL_cleanse(plaintext.data(), plaintext.size());
            error = "Peer key or destination authorization changed during frame verification";
            return false;
        }
    }
    if (!Authenticate(peer, embeddedProof) || !Authorize(peer, topic)) {
        OPENSSL_cleanse(plaintext.data(), plaintext.size());
        error = "Embedded peer authentication failed, was replayed, or is no longer authorized";
        return false;
    }
    frame = std::move(plaintext);
    error.clear();
    return true;
}

bool OpenSslSecurityProvider::VerifyFrame(
    std::string_view peer, std::string_view topic, std::span<const std::byte> proof,
    std::span<const std::byte> frame, std::string& error) {
    std::vector<std::byte> plaintext;
    return UnprotectFrame(peer, topic, proof, frame, plaintext, error);
}

} // namespace GPlatform::Events::Distributed
