#include <GPlatform/Runtime/Android/AndroidRewardService.hpp>

#include <cassert>
#include <string>
#include <unordered_set>
#include <vector>

using namespace GPlatform::Runtime::Android;

namespace {
class Store final : public IAndroidRewardStore {
public:
    AndroidRewardCommitResult Commit(const AndroidRewardGrant& grant) noexcept override {
        if (fail) return AndroidRewardCommitResult::StorageFailure;
        if (!keys.insert(grant.idempotencyKey).second)
            return AndroidRewardCommitResult::AlreadyCommitted;
        grants.push_back(grant);
        return AndroidRewardCommitResult::Committed;
    }
    bool fail{};
    std::unordered_set<std::string> keys;
    std::vector<AndroidRewardGrant> grants;
};
class RewardEvents final : public IAndroidRewardEvents {
public:
    void OnRewardGranted(const AndroidRewardGrant& grant, bool duplicate) noexcept override {
        granted.push_back(grant); duplicateFlags.push_back(duplicate);
    }
    void OnRewardRejected(std::string_view id, std::string_view reason) noexcept override {
        rejected.emplace_back(std::string(id), std::string(reason));
    }
    std::vector<AndroidRewardGrant> granted;
    std::vector<bool> duplicateFlags;
    std::vector<std::pair<std::string, std::string>> rejected;
};
class AdsEvents final : public IAndroidAdsEvents {
public:
    void OnAdEvent(const AndroidAdEvent& event) noexcept override { received.push_back(event); }
    void OnAdsDiagnostic(const AndroidAdsDiagnostic&) noexcept override {}
    void OnPrivacyOptionsResult(bool, std::string_view) noexcept override {}
    std::vector<AndroidAdEvent> received;
};
class Verifier final : public IAndroidServerRewardVerifier {
public:
    bool Verify(const AndroidAdEvent&, std::string_view session,
                std::string& transaction) noexcept override {
        if (!valid || session != expectedSession) return false;
        transaction = transactionId;
        return true;
    }
    bool valid{true};
    std::string expectedSession{"session-A"};
    std::string transactionId{"ssv-transaction-9001"};
};
AndroidAdEvent reward(std::string unit = "coins-ad", std::uint64_t request = 42,
                      std::string item = "coins", std::int32_t amount = 100) {
    return {std::move(unit), request, AndroidAdEventType::RewardEarned,
            0, {}, std::move(item), amount};
}
}

int main() {
    Store store; RewardEvents rewards; AdsEvents ads;
    AndroidRewardService service("session-A", store, rewards, ads);
    assert(service.Configure({{"coins-100", "coins-ad", "coins", 100,
                               AndroidRewardVerification::ClientCallback}}));
    service.OnAdEvent(reward());
    assert(store.grants.size() == 1 && rewards.granted.size() == 1);
    assert(store.grants[0].rewardId == "coins-100");
    assert(store.grants[0].idempotencyKey == "session-A/coins-ad/42");
    assert(!rewards.duplicateFlags[0]);
    assert(ads.received.size() == 1);

    // Replayed callbacks and a recreated service are deduplicated by the durable store.
    service.OnAdEvent(reward());
    assert(store.grants.size() == 1);
    assert(rewards.granted.size() == 2 && rewards.duplicateFlags[1]);
    Store wrongSessionStore; RewardEvents wrongSessionRewards; AdsEvents wrongSessionAds;
    AndroidRewardService wrongSession("session-B", wrongSessionStore, wrongSessionRewards, wrongSessionAds);
    assert(wrongSession.Configure({{"coins-100", "coins-ad", "coins", 100,
                                    AndroidRewardVerification::ClientCallback}}));
    wrongSession.OnAdEvent(reward());
    assert(wrongSessionStore.grants.size() == 1); // Session-scoped identity is intentionally distinct.

    // Contract mismatch cannot reach the save store.
    service.OnAdEvent(reward("coins-ad", 43, "gems", 100));
    service.OnAdEvent(reward("coins-ad", 44, "coins", 101));
    service.OnAdEvent(reward("unknown-ad", 45));
    assert(store.grants.size() == 1 && rewards.rejected.size() == 3);

    // Persistence failure is not acknowledged as a grant.
    Store failingStore; RewardEvents failingRewards; AdsEvents failingAds;
    failingStore.fail = true;
    AndroidRewardService failing("session-A", failingStore, failingRewards, failingAds);
    assert(failing.Configure({{"coins-100", "coins-ad", "coins", 100,
                               AndroidRewardVerification::ClientCallback}}));
    failing.OnAdEvent(reward("coins-ad", 46));
    assert(failingRewards.granted.empty() && failingRewards.rejected.size() == 1);

    // Server-side mode requires an authoritative verifier and globally deduplicates SSV transactions.
    Verifier verifier;
    Store ssvStore; RewardEvents ssvRewards; AdsEvents ssvAds;
    AndroidRewardService ssv("session-A", ssvStore, ssvRewards, ssvAds, &verifier);
    assert(ssv.Configure({{"premium-coins", "premium-ad", "coins", 500,
                           AndroidRewardVerification::ServerSideVerified}}));
    ssv.OnAdEvent(reward("premium-ad", 77, "coins", 500));
    assert(ssvStore.grants.size() == 1);
    assert(ssvStore.grants[0].idempotencyKey == "ssv/ssv-transaction-9001");
    assert(ssvStore.grants[0].serverTransactionId == "ssv-transaction-9001");
    ssv.OnAdEvent(reward("premium-ad", 78, "coins", 500));
    assert(ssvStore.grants.size() == 1);
    assert(ssvRewards.granted.size() == 2 && ssvRewards.duplicateFlags[1]);

    verifier.valid = false;
    ssv.OnAdEvent(reward("premium-ad", 79, "coins", 500));
    assert(ssvStore.grants.size() == 1 && ssvRewards.rejected.size() == 1);

    // SSV cannot be selected without a verifier, and invalid contracts are rejected.
    Store noVerifierStore; RewardEvents noVerifierRewards; AdsEvents noVerifierAds;
    AndroidRewardService noVerifier("session-A", noVerifierStore, noVerifierRewards, noVerifierAds);
    assert(!noVerifier.Configure({{"premium-coins", "premium-ad", "coins", 500,
                                   AndroidRewardVerification::ServerSideVerified}}));
    Store invalidStore; RewardEvents invalidRewards; AdsEvents invalidAds;
    AndroidRewardService invalid("session-A", invalidStore, invalidRewards, invalidAds);
    assert(!invalid.Configure({{"", "coins-ad", "coins", 100,
                                AndroidRewardVerification::ClientCallback}}));
    assert(!invalid.Configure({{"a", "coins-ad", "coins", 100,
                                AndroidRewardVerification::ClientCallback},
                               {"b", "coins-ad", "gems", 10,
                                AndroidRewardVerification::ClientCallback}}));
    return 0;
}
