#pragma once

#include <GPlatform/Runtime/Android/AndroidAdsRuntime.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GPlatform::Runtime::Android {

enum class AndroidRewardVerification : std::uint8_t {
    ClientCallback,
    ServerSideVerified
};

enum class AndroidRewardCommitResult : std::uint8_t {
    Committed,
    AlreadyCommitted,
    Rejected,
    StorageFailure
};

struct AndroidRewardContract final {
    std::string rewardId;
    std::string adUnitKey;
    std::string item;
    std::int32_t amount{};
    AndroidRewardVerification verification{AndroidRewardVerification::ClientCallback};
};

struct AndroidRewardGrant final {
    std::string rewardId;
    std::string item;
    std::int32_t amount{};
    std::string sessionId;
    std::string adUnitKey;
    std::uint64_t requestId{};
    std::string idempotencyKey;
    std::string serverTransactionId;
};

/**
 * The game save system implements this boundary. Commit must atomically persist
 * the grant and its idempotency key before returning Committed. Duplicate keys
 * must return AlreadyCommitted without applying the currency/item a second time.
 */
class IAndroidRewardStore {
public:
    virtual ~IAndroidRewardStore() = default;
    [[nodiscard]] virtual AndroidRewardCommitResult Commit(
        const AndroidRewardGrant& grant) noexcept = 0;
};

/**
 * Server-side verification adapter. Implementations correlate the ad unit and
 * request with a verified SSV notification recorded by the game's backend.
 * This is deliberately not a client-side signature check.
 */
class IAndroidServerRewardVerifier {
public:
    virtual ~IAndroidServerRewardVerifier() = default;
    [[nodiscard]] virtual bool Verify(
        const AndroidAdEvent& event, std::string_view sessionId,
        std::string& authoritativeTransactionId) noexcept = 0;
};

class IAndroidRewardEvents {
public:
    virtual ~IAndroidRewardEvents() = default;
    virtual void OnRewardGranted(const AndroidRewardGrant& grant,
                                 bool alreadyCommitted) noexcept = 0;
    virtual void OnRewardRejected(std::string_view rewardId,
                                  std::string_view reason) noexcept = 0;
};

/**
 * Level 6 reward authority. Place this object between AndroidAdsRuntime and
 * the game's event sink. AdsRuntime first validates the ad request generation
 * and exact SDK reward payload; this service then validates the game reward
 * contract, verifies SSV when required, and commits through the durable store.
 */
class AndroidRewardService final : public IAndroidAdsEvents {
public:
    AndroidRewardService(std::string sessionId, IAndroidRewardStore& store,
                         IAndroidRewardEvents& rewardEvents,
                         IAndroidAdsEvents& downstream,
                         IAndroidServerRewardVerifier* verifier = nullptr) noexcept
        : sessionId_(std::move(sessionId)), store_(store),
          rewardEvents_(rewardEvents), downstream_(downstream), verifier_(verifier) {}

    AndroidRewardService(const AndroidRewardService&) = delete;
    AndroidRewardService& operator=(const AndroidRewardService&) = delete;

    [[nodiscard]] bool Configure(std::vector<AndroidRewardContract> contracts) {
        if (configured_ || sessionId_.empty() || sessionId_.size() > 128) return false;
        std::unordered_set<std::string> ids;
        std::unordered_set<std::string> units;
        for (const auto& contract : contracts) {
            if (contract.rewardId.empty() || contract.rewardId.size() > 96 ||
                contract.adUnitKey.empty() || contract.adUnitKey.size() > 96 ||
                contract.item.empty() || contract.item.size() > 64 ||
                contract.amount <= 0 || !ids.insert(contract.rewardId).second ||
                !units.insert(contract.adUnitKey).second ||
                (contract.verification == AndroidRewardVerification::ServerSideVerified && !verifier_))
                return false;
        }
        contracts_ = std::move(contracts);
        configured_ = true;
        return true;
    }

    void OnAdEvent(const AndroidAdEvent& event) noexcept override {
        if (event.type == AndroidAdEventType::RewardEarned) ProcessReward(event);
        downstream_.OnAdEvent(event);
    }

    void OnAdsDiagnostic(const AndroidAdsDiagnostic& diagnostic) noexcept override {
        downstream_.OnAdsDiagnostic(diagnostic);
    }

    void OnPrivacyOptionsResult(bool success, std::string_view message) noexcept override {
        downstream_.OnPrivacyOptionsResult(success, message);
    }

    [[nodiscard]] const std::string& SessionId() const noexcept { return sessionId_; }

private:
    void Reject(std::string_view rewardId, std::string_view reason) noexcept {
        rewardEvents_.OnRewardRejected(rewardId, reason);
    }

    void ProcessReward(const AndroidAdEvent& event) noexcept {
        if (!configured_ || event.requestId == 0) {
            Reject({}, "Reward service is not configured or request identity is invalid.");
            return;
        }
        const AndroidRewardContract* contract = nullptr;
        for (const auto& candidate : contracts_) {
            if (candidate.adUnitKey == event.key) { contract = &candidate; break; }
        }
        if (!contract || event.rewardItem != contract->item ||
            event.rewardAmount != contract->amount) {
            Reject(contract ? std::string_view(contract->rewardId) : std::string_view{},
                   "Reward callback does not match a configured game reward contract.");
            return;
        }

        AndroidRewardGrant grant;
        grant.rewardId = contract->rewardId;
        grant.item = contract->item;
        grant.amount = contract->amount;
        grant.sessionId = sessionId_;
        grant.adUnitKey = event.key;
        grant.requestId = event.requestId;
        grant.idempotencyKey = sessionId_ + "/" + event.key + "/" +
                               std::to_string(event.requestId);

        if (contract->verification == AndroidRewardVerification::ServerSideVerified) {
            if (!verifier_ || !verifier_->Verify(event, sessionId_, grant.serverTransactionId) ||
                grant.serverTransactionId.empty()) {
                Reject(contract->rewardId, "No authoritative server-side verification receipt was found.");
                return;
            }
            // A server transaction is globally idempotent across client sessions.
            grant.idempotencyKey = "ssv/" + grant.serverTransactionId;
        }

        const auto result = store_.Commit(grant);
        if (result == AndroidRewardCommitResult::Committed) {
            rewardEvents_.OnRewardGranted(grant, false);
        } else if (result == AndroidRewardCommitResult::AlreadyCommitted) {
            rewardEvents_.OnRewardGranted(grant, true);
        } else {
            Reject(contract->rewardId, result == AndroidRewardCommitResult::StorageFailure
                ? "Reward persistence failed; no reward was acknowledged."
                : "Reward store rejected the grant.");
        }
    }

    std::string sessionId_;
    IAndroidRewardStore& store_;
    IAndroidRewardEvents& rewardEvents_;
    IAndroidAdsEvents& downstream_;
    IAndroidServerRewardVerifier* verifier_{};
    std::vector<AndroidRewardContract> contracts_;
    bool configured_{};
};

} // namespace GPlatform::Runtime::Android
