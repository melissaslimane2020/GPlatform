#include <GPlatform/Runtime/Android/AndroidAdsRuntime.hpp>

#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Runtime::Android;

namespace {
class FakeBackend final : public IAndroidAdsBackend {
public:
    bool IsReady() const noexcept override { return ready; }
    bool Load(std::string_view key, AndroidAdFormat format, std::uint64_t id) noexcept override {
        loads.emplace_back(std::string(key), format, id);
        return accept;
    }
    bool Show(std::string_view key, AndroidAdFormat format, std::uint64_t id) noexcept override {
        shows.emplace_back(std::string(key), format, id);
        return accept;
    }
    void SetPersistentAdVisible(std::string_view key, bool visible) noexcept override {
        visibility.emplace_back(std::string(key), visible);
    }
    void Destroy(std::string_view key) noexcept override { destroyed.emplace_back(key); }
    void DestroyAll() noexcept override { ++destroyAllCount; }
    bool accept{true};
    bool ready{true};
    int destroyAllCount{};
    std::vector<std::tuple<std::string, AndroidAdFormat, std::uint64_t>> loads, shows;
    std::vector<std::pair<std::string, bool>> visibility;
    std::vector<std::string> destroyed;
};

class FakeEvents final : public IAndroidAdsEvents {
public:
    void OnAdEvent(const AndroidAdEvent& event) noexcept override { received.push_back(event); }
    std::vector<AndroidAdEvent> received;
};

AndroidAdUnit unit(std::string key, AndroidAdFormat format) {
    AndroidAdUnit result;
    result.key = std::move(key);
    result.format = format;
    if (format == AndroidAdFormat::Rewarded || format == AndroidAdFormat::RewardedInterstitial) {
        result.rewardItem = "coins";
        result.rewardAmount = 25;
    }
    return result;
}
}

int main() {
    FakeBackend backend;
    FakeEvents events;
    AndroidAdsRuntime runtime(backend, events);
    assert(runtime.Configure({
        unit("banner", AndroidAdFormat::Banner),
        unit("adaptive", AndroidAdFormat::AdaptiveBanner),
        unit("interstitial", AndroidAdFormat::Interstitial),
        unit("rewarded", AndroidAdFormat::Rewarded),
        unit("rewarded-interstitial", AndroidAdFormat::RewardedInterstitial),
        unit("native", AndroidAdFormat::Native),
        unit("app-open", AndroidAdFormat::AppOpen)}));

    // UMP consent and completed GMA initialization are both mandatory.
    assert(!runtime.Load("banner"));
    runtime.SetConsentAndSdkReady(true, false);
    assert(!runtime.Load("banner"));
    backend.ready = false;
    runtime.SetConsentAndSdkReady(true, true);
    assert(!runtime.Load("banner"));
    backend.ready = true;
    runtime.SetConsentAndSdkReady(true, true);

    // All seven stable formats use the same request lifecycle but retain format identity.
    const std::vector<std::string> keys{
        "banner", "adaptive", "interstitial", "rewarded",
        "rewarded-interstitial", "native", "app-open"};
    for (const auto& key : keys) {
        assert(runtime.Load(key));
        const auto id = runtime.RequestId(key);
        assert(id != 0);
        runtime.OnBackendEvent({key, id, AndroidAdEventType::Loaded});
        assert(runtime.State(key) == AndroidAdState::Loaded);
        assert(runtime.Show(key));
        assert(runtime.State(key) == AndroidAdState::Showing);
    }
    assert(backend.loads.size() == 7);
    assert(backend.shows.size() == 7);

    // Stale callbacks cannot mutate a newer request.
    const auto oldId = runtime.RequestId("interstitial");
    runtime.OnBackendEvent({"interstitial", oldId, AndroidAdEventType::Dismissed});
    assert(runtime.State("interstitial") == AndroidAdState::Idle);
    assert(runtime.Load("interstitial"));
    const auto newId = runtime.RequestId("interstitial");
    assert(newId > oldId);
    runtime.OnBackendEvent({"interstitial", oldId, AndroidAdEventType::Loaded});
    assert(runtime.State("interstitial") == AndroidAdState::Loading);

    // Reward callbacks are format-scoped and accepted only once per display.
    const auto rewardId = runtime.RequestId("rewarded");
    runtime.OnBackendEvent({"rewarded", rewardId, AndroidAdEventType::RewardEarned,
                            0, {}, "coins", 25});
    assert(events.received.back().type == AndroidAdEventType::RewardEarned);
    const auto eventCount = events.received.size();
    runtime.OnBackendEvent({"rewarded", rewardId, AndroidAdEventType::RewardEarned,
                            0, {}, "coins", 25});
    assert(events.received.size() == eventCount);
    const auto interstitialId = runtime.RequestId("interstitial");
    runtime.OnBackendEvent({"interstitial", interstitialId, AndroidAdEventType::RewardEarned,
                            0, {}, "coins", 25});
    assert(events.received.size() == eventCount);

    // Lifecycle hides persistent ads, restores them on resume, and releases on stop.
    runtime.OnLifecyclePause();
    assert(!backend.visibility.empty() && !backend.visibility.back().second);
    runtime.OnLifecycleResume();
    assert(backend.visibility.back().second);
    runtime.OnLifecycleStop();
    assert(runtime.State("banner") == AndroidAdState::Idle);

    // Consent revocation tears down outstanding inventory immediately.
    runtime.OnLifecycleResume();
    assert(runtime.Load("banner"));
    runtime.OnBackendEvent({"banner", runtime.RequestId("banner"), AndroidAdEventType::Loaded});
    runtime.SetConsentAndSdkReady(false, true);
    assert(runtime.State("banner") == AndroidAdState::Idle);

    runtime.OnLifecycleDestroy();
    assert(backend.destroyAllCount == 1);
    assert(runtime.State("banner") == AndroidAdState::Destroyed);
    assert(!runtime.Load("banner"));

    // The JNI host transports typed events through the versioned C ABI.
    FakeBackend hostBackend;
    FakeEvents hostEvents;
    AndroidAdsRuntime hostRuntime(hostBackend, hostEvents);
    assert(hostRuntime.Configure({unit("jni-unit", AndroidAdFormat::Interstitial)}));
    hostRuntime.SetConsentAndSdkReady(true, true);
    assert(hostRuntime.Load("jni-unit"));
    GpAndroidAdEventV1 raw{};
    raw.struct_size = sizeof(raw);
    raw.event_type = GP_ANDROID_AD_LOADED;
    raw.request_id = hostRuntime.RequestId("jni-unit");
    std::strncpy(raw.unit_key, "jni-unit", sizeof(raw.unit_key) - 1);
    hostRuntime.OnHostEvent(raw);
    assert(hostRuntime.State("jni-unit") == AndroidAdState::Loaded);
    return 0;
}
