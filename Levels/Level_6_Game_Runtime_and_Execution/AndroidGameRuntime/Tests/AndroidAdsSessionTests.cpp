#include <GPlatform/Runtime/Android/AndroidAdsSession.hpp>

#include <cassert>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace GPlatform::Runtime::Android;

namespace {
struct HostState {
    bool ready{true};
    bool foreground{};
    std::vector<std::string> loaded;
    std::vector<std::string> shown;
    std::vector<GpAndroidAdEventV1> events;
};
int32_t ready(void* user) { return static_cast<HostState*>(user)->ready ? 1 : 0; }
int32_t load(void* user, const char* key, uint64_t) {
    static_cast<HostState*>(user)->loaded.emplace_back(key); return 1;
}
int32_t show(void* user, const char* key, uint64_t) {
    static_cast<HostState*>(user)->shown.emplace_back(key); return 1;
}
int32_t destroy(void*, const char*) { return 1; }
int32_t visible(void*, const char*, int32_t) { return 1; }
int32_t foreground(void* user, int32_t value) { static_cast<HostState*>(user)->foreground = value != 0; return 1; }
int32_t poll(void* user, GpAndroidAdEventV1* out) {
    auto& events = static_cast<HostState*>(user)->events;
    if (events.empty()) return 0;
    *out = events.front(); events.erase(events.begin()); return 1;
}
void shutdown(void*) {}
int32_t privacy(void*) { return 1; }
int32_t screen(void*, const char*) { return 1; }

void* openManifest(void* store, const char* path) {
    return store && path && std::string_view(path) == "gplatform-runtime-manifest.json" ? store : nullptr;
}
int64_t manifestSize(void* asset) {
    return asset ? static_cast<std::int64_t>(static_cast<std::string*>(asset)->size()) : -1;
}
int64_t readManifest(void* asset, void* destination, uint64_t bytes) {
    if (!asset || !destination) return -1;
    const auto& json = *static_cast<std::string*>(asset);
    if (bytes > json.size()) return -1;
    std::memcpy(destination, json.data(), static_cast<std::size_t>(bytes));
    return static_cast<int64_t>(bytes);
}
int64_t seekManifest(void*, int64_t, int32_t) { return -1; }
void closeManifest(void*) {}

GpAndroidAdEventV1 event(std::string key, std::uint64_t id, std::uint32_t type) {
    GpAndroidAdEventV1 result{};
    result.struct_size = sizeof(result);
    result.event_type = type;
    result.request_id = id;
    std::strncpy(result.unit_key, key.c_str(), sizeof(result.unit_key) - 1);
    return result;
}

const char* manifest = R"json({
  "schema":"gplatform.android-runtime-manifest.v1",
  "exportId":"ads-session-test",
  "project":{"id":"project","name":"Project","version":"1"},
  "entrySceneId":"MainMenu",
  "runtimeApiVersion":"1",
  "renderer":{"backend":"vulkan","requiredCapabilities":[]},
  "android":{"applicationId":"com.example.game","abis":["arm64-v8a"]},
  "androidHost":{"abiVersion":1,"assetProviderApiVersion":1,"runtimeLibrary":"libgplatform_runtime.so","gameActivityVersion":"1","runtimeManifestProviderPath":"gplatform-runtime-manifest.json"},
  "ads":{
    "provider":"admob","sdkLine":"next-gen","appId":"ca-app-pub-1234567890123456~1234567890",
    "testMode":true,
    "consent":{"required":true,"provider":"ump","tagForUnderAgeOfConsent":false},
    "audience":{"ageTreatment":"unspecified","maxAdContentRating":"PG"},
    "adUnits":[
      {"id":"banner-main","format":"adaptive_banner","testUnitId":"ca-app-pub-1234567890123456/1234567890","productionUnitId":"ca-app-pub-1234567890123456/1234567890","enabled":true,"placement":"bottom","maxPresentationsPerSession":4,"minimumPresentationIntervalMs":1000},
      {"id":"level-reward","format":"rewarded","testUnitId":"ca-app-pub-1234567890123456/1234567890","productionUnitId":"ca-app-pub-1234567890123456/1234567890","enabled":true,"reward":{"item":"coins","amount":50}},
      {"id":"level-interstitial","format":"interstitial","testUnitId":"ca-app-pub-1234567890123456/1234567890","productionUnitId":"ca-app-pub-1234567890123456/1234567890","enabled":true,"trigger":"level-complete"},
      {"id":"disabled-unit","format":"banner","testUnitId":"ca-app-pub-1234567890123456/1234567890","productionUnitId":"ca-app-pub-1234567890123456/1234567890","enabled":false}
    ]
  },
  "nativeLibraries":{},"assets":{"dependencyClosureSha256":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","dependencies":[]},
  "contentDocuments":[],"shaderArtifacts":[],"integration":{}
})json";
}

int main() {
    HostState host;
    GpAndroidAdsApiV1 api{};
    api.struct_size = sizeof(api);
    api.abi_version = GPLATFORM_ANDROID_ADS_API_V1;
    api.user_data = &host;
    api.is_ready = &ready;
    api.load = &load;
    api.show = &show;
    api.destroy = &destroy;
    api.set_visible = &visible;
    api.set_foreground = &foreground;
    api.poll_event = &poll;
    api.shutdown = &shutdown;
    api.request_privacy_options = &privacy;
    api.set_game_screen = &screen;

    class Events final : public IAndroidAdsEvents {
    public:
        void OnAdEvent(const AndroidAdEvent& e) noexcept override { received.push_back(e); }
        std::vector<AndroidAdEvent> received;
    } events;

    AndroidAdsSession session(&api, events);
    std::string error;
    assert(session.ConfigureFromRuntimeManifest(manifest, error));
    assert(error.empty());
    assert(session.Configured());
    host.ready = false;
    session.RefreshReadiness();
    assert(!session.GameApi().CanRequestAds());
    host.ready = true;
    session.RefreshReadiness();
    assert(session.GameApi().CanRequestAds());
    session.OnResume();
    assert(host.foreground);
    assert(session.GameApi().CanRequestAds());
    assert(session.GameApi().Load("banner-main"));
    assert(host.loaded.size() == 1 && host.loaded.back() == "banner-main");
    const auto bannerId = session.Runtime().RequestId("banner-main");
    host.events.push_back(event("banner-main", bannerId, GP_ANDROID_AD_LOADED));
    session.PumpHostEvents();
    assert(session.GameApi().IsReady("banner-main"));
    assert(session.GameApi().Show("banner-main"));
    assert(host.shown.size() == 1);

    assert(session.GameApi().Load("level-reward"));
    const auto rewardId = session.Runtime().RequestId("level-reward");
    host.events.push_back(event("level-reward", rewardId, GP_ANDROID_AD_LOADED));
    session.PumpHostEvents();
    assert(session.GameApi().Show("level-reward"));
    auto reward = event("level-reward", rewardId, GP_ANDROID_AD_REWARD_EARNED);
    reward.reward_amount = 50;
    std::strncpy(reward.reward_item, "coins", sizeof(reward.reward_item) - 1);
    host.events.push_back(reward);
    session.PumpHostEvents();
    assert(!events.received.empty());
    assert(events.received.back().type == AndroidAdEventType::RewardEarned);

    assert(!session.GameApi().Load("disabled-unit"));
    assert(!session.GameApi().Load("missing-unit"));
    assert(session.DispatchGameTrigger("level-complete", 1000));
    assert(host.loaded.back() == "level-interstitial");
    session.OnPause();
    assert(!host.foreground);
    session.OnStop();
    session.OnDestroy();

    // The host path reads the packaged manifest through the versioned Level 2 asset API.
    std::string packagedManifest(manifest);
    GpAndroidAssetApiV1 assetApi{};
    assetApi.struct_size = sizeof(assetApi);
    assetApi.abi_version = GPLATFORM_ANDROID_ASSET_API_V1;
    assetApi.open = &openManifest;
    assetApi.size = &manifestSize;
    assetApi.read = &readManifest;
    assetApi.seek = &seekManifest;
    assetApi.close = &closeManifest;
    GpAndroidRuntimeHostV1 runtimeHost{};
    runtimeHost.struct_size = sizeof(runtimeHost);
    runtimeHost.abi_version = GPLATFORM_ANDROID_RUNTIME_ABI_V1;
    runtimeHost.asset_store = &packagedManifest;
    runtimeHost.asset_api = &assetApi;
    runtimeHost.runtime_manifest_asset_path = "gplatform-runtime-manifest.json";
    runtimeHost.ads_api = &api;
    AndroidAdsSession fromHost(&api, events);
    assert(fromHost.ConfigureFromHost(runtimeHost, error));
    assert(fromHost.Configured());
    assert(fromHost.Runtime().State("banner-main") == AndroidAdState::Idle);

    AndroidAdsSession invalid(&api, events);
    const std::string malformed = "{\"schema\":\"gplatform.android-runtime-manifest.v1\",\"ads\":{";
    assert(!invalid.ConfigureFromRuntimeManifest(malformed, error));
    assert(!invalid.Configured());

    AndroidAdsSession noAds(&api, events);
    const std::string noAdsManifest = R"json({"schema":"gplatform.android-runtime-manifest.v1"})json";
    assert(noAds.ConfigureFromRuntimeManifest(noAdsManifest, error));
    assert(noAds.Configured());
    assert(!noAds.GameApi().Load("anything"));
    return 0;
}
