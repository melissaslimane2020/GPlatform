#include <GPlatform/Runtime/Android/AndroidAdsRuntime.hpp>
#include <GPlatform/Runtime/Android/AndroidGameAds.hpp>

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
    bool RequestPrivacyOptions() noexcept override { ++privacyRequests; return privacyAccept; }
    bool PrivacyOptionsAvailable() const noexcept override { return privacyAvailable; }
    bool SetCurrentGameScreen(std::string_view screen) noexcept override {
        gameScreens.emplace_back(screen); return screenAccept;
    }
    bool accept{true};
    bool ready{true};
    int destroyAllCount{};
    int privacyRequests{};
    bool privacyAccept{true};
    bool privacyAvailable{true};
    bool screenAccept{true};
    std::vector<std::string> gameScreens;
    std::vector<std::tuple<std::string, AndroidAdFormat, std::uint64_t>> loads, shows;
    std::vector<std::pair<std::string, bool>> visibility;
    std::vector<std::string> destroyed;
};

class FakeEvents final : public IAndroidAdsEvents {
public:
    void OnAdEvent(const AndroidAdEvent& event) noexcept override { received.push_back(event); }
    void OnAdsDiagnostic(const AndroidAdsDiagnostic& diagnostic) noexcept override {
        diagnostics.push_back(diagnostic);
    }
    void OnPrivacyOptionsResult(bool success, std::string_view message) noexcept override {
        privacyResults.emplace_back(success, std::string(message));
    }
    std::vector<AndroidAdEvent> received;
    std::vector<AndroidAdsDiagnostic> diagnostics;
    std::vector<std::pair<bool, std::string>> privacyResults;
};

int32_t alwaysReady(void*) { return 1; }
int32_t acceptPrivacyRequest(void*) { return 1; }
int32_t privacyOptionsAvailable(void*) { return 1; }
int32_t acceptGameScreen(void*, const char* screen) { return screen && *screen ? 1 : 0; }

AndroidAdUnit unit(std::string key, AndroidAdFormat format) {
    AndroidAdUnit result;
    result.key = std::move(key);
    result.format = format;
    if (format == AndroidAdFormat::Interstitial) result.trigger = "level-complete";
    if (format == AndroidAdFormat::Rewarded || format == AndroidAdFormat::RewardedInterstitial) {
        result.rewardItem = "coins";
        result.rewardAmount = 25;
    }
    return result;
}
}

int main() {
    // Existing ABI v1 hosts remain usable when they provide only the original API prefix.
    GpAndroidAdsApiV1 legacyApi{};
    legacyApi.struct_size = static_cast<std::uint32_t>(
        offsetof(GpAndroidAdsApiV1, request_privacy_options));
    legacyApi.abi_version = GPLATFORM_ANDROID_ADS_API_V1;
    legacyApi.is_ready = &alwaysReady;
    AndroidAdsHostBackend legacyBackend(&legacyApi);
    assert(legacyBackend.IsReady());
    assert(!legacyBackend.RequestPrivacyOptions());
    assert(!legacyBackend.PrivacyOptionsAvailable());
    assert(!legacyBackend.SetCurrentGameScreen("MainMenu"));
    legacyApi.struct_size = offsetof(GpAndroidAdsApiV1, set_game_screen);
    legacyApi.request_privacy_options = &acceptPrivacyRequest;
    legacyApi.set_game_screen = &acceptGameScreen;
    AndroidAdsHostBackend privacyOnlyBackend(&legacyApi);
    assert(privacyOnlyBackend.RequestPrivacyOptions());
    assert(!privacyOnlyBackend.PrivacyOptionsAvailable());
    assert(!privacyOnlyBackend.SetCurrentGameScreen("MainMenu"));
    legacyApi.struct_size = sizeof(GpAndroidAdsApiV1);
    legacyApi.privacy_options_available = &privacyOptionsAvailable;
    AndroidAdsHostBackend extendedBackend(&legacyApi);
    assert(extendedBackend.IsReady());
    assert(extendedBackend.RequestPrivacyOptions());
    assert(extendedBackend.PrivacyOptionsAvailable());
    assert(extendedBackend.SetCurrentGameScreen("MainMenu"));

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

    // The active scene is forwarded through the optional tail of the versioned host API.
    assert(runtime.SetCurrentGameScreen("MainMenu"));
    assert(backend.gameScreens.size() == 1 && backend.gameScreens.back() == "MainMenu");
    assert(!runtime.SetCurrentGameScreen(std::string(129, 'x')));
    assert(!runtime.SetCurrentGameScreen("Main Menu "));
    assert(!runtime.SetCurrentGameScreen("القائمة"));

    // The game settings/privacy menu queries the current UMP requirement before
    // rendering its Privacy Options row, then requests the form through Level 6.
    assert(runtime.PrivacyOptionsAvailable());
    backend.privacyAvailable = false;
    assert(!runtime.PrivacyOptionsAvailable());
    backend.privacyAvailable = true;
    assert(runtime.ShowPrivacyOptionsForm());
    assert(backend.privacyRequests == 1);
    backend.privacyAccept = false;
    assert(!runtime.ShowPrivacyOptionsForm());
    assert(backend.privacyRequests == 2);
    backend.privacyAccept = true;
    runtime.OnLifecyclePause();
    assert(!runtime.ShowPrivacyOptionsForm());
    runtime.OnLifecycleResume();
    assert(runtime.ShowPrivacyOptionsForm());
    assert(backend.privacyRequests == 3);

    GpAndroidAdEventV1 privacyResult{};
    privacyResult.struct_size = sizeof(privacyResult);
    privacyResult.event_type = GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED;
    std::strncpy(privacyResult.unit_key, "__gplatform_privacy__",
                 sizeof(privacyResult.unit_key) - 1);
    runtime.OnHostEvent(privacyResult);
    assert(events.privacyResults.size() == 1 && events.privacyResults.back().first);
    privacyResult.event_type = GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED;
    std::strncpy(privacyResult.message, "UMP form failed", sizeof(privacyResult.message) - 1);
    runtime.OnHostEvent(privacyResult);
    assert(events.privacyResults.size() == 2 && !events.privacyResults.back().first);
    assert(events.privacyResults.back().second == "UMP form failed");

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
        "banner", "adaptive", "rewarded",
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
    assert(backend.loads.size() == 6);
    assert(backend.shows.size() == 6);

    // Real game transitions dispatch configured interstitials through safe points.
    FakeBackend triggerBackend; FakeEvents triggerEvents;
    AndroidAdsRuntime triggerRuntime(triggerBackend, triggerEvents);
    auto levelComplete = unit("level-complete-ad", AndroidAdFormat::Interstitial);
    levelComplete.trigger = "level-complete";
    auto chapterComplete = unit("chapter-ad", AndroidAdFormat::Interstitial);
    chapterComplete.trigger = "chapter-complete";
    assert(triggerRuntime.Configure({levelComplete, chapterComplete}));
    triggerRuntime.SetConsentAndSdkReady(true, true);
    assert(!triggerRuntime.DispatchGameTrigger("player-died", 1000));
    assert(triggerBackend.loads.empty());
    assert(triggerRuntime.DispatchGameTrigger("level-complete", 1000));
    assert(triggerBackend.loads.size() == 1);
    const auto pendingId = triggerRuntime.RequestId("level-complete-ad");
    triggerRuntime.OnBackendEvent({"level-complete-ad", pendingId, AndroidAdEventType::Loaded});
    assert(triggerRuntime.State("level-complete-ad") == AndroidAdState::Showing);
    assert(triggerBackend.shows.size() == 1);
    triggerRuntime.OnBackendEvent({"level-complete-ad", pendingId, AndroidAdEventType::Shown});
    triggerRuntime.OnBackendEvent({"level-complete-ad", pendingId, AndroidAdEventType::Dismissed});
    assert(triggerRuntime.State("level-complete-ad") == AndroidAdState::Loading);
    assert(triggerBackend.loads.size() == 2); // Preload after consumption.
    const auto reloadId = triggerRuntime.RequestId("level-complete-ad");
    triggerRuntime.OnBackendEvent({"level-complete-ad", reloadId, AndroidAdEventType::Loaded});
    assert(triggerRuntime.State("level-complete-ad") == AndroidAdState::Loaded);
    assert(triggerRuntime.DispatchGameTrigger("level-complete", 30000));
    assert(triggerBackend.shows.size() == 1); // Cooldown blocks consecutive presentation.
    assert(triggerRuntime.DispatchGameTrigger("chapter-complete", 130000));
    assert(triggerBackend.loads.size() == 3);
    const auto chapterId = triggerRuntime.RequestId("chapter-ad");
    triggerRuntime.OnBackendEvent({"chapter-ad", chapterId, AndroidAdEventType::Loaded});
    assert(triggerRuntime.State("chapter-ad") == AndroidAdState::Showing);
    assert(triggerBackend.shows.size() == 2);
    assert(!triggerRuntime.Show("chapter-ad"));

    // Trigger routing also covers persistent Banner/Native inventory and App Open.
    FakeBackend mixedTriggerBackend; FakeEvents mixedTriggerEvents;
    AndroidAdsRuntime mixedTriggerRuntime(mixedTriggerBackend, mixedTriggerEvents);
    auto triggeredBanner = unit("trigger-banner", AndroidAdFormat::Banner);
    triggeredBanner.trigger = "return-to-menu";
    auto triggeredNative = unit("trigger-native", AndroidAdFormat::Native);
    triggeredNative.trigger = "return-to-menu";
    auto triggeredAppOpen = unit("trigger-app-open", AndroidAdFormat::AppOpen);
    triggeredAppOpen.trigger = "return-to-menu";
    assert(mixedTriggerRuntime.Configure({triggeredBanner, triggeredNative, triggeredAppOpen}));
    mixedTriggerRuntime.SetConsentAndSdkReady(true, true);
    mixedTriggerRuntime.TickInventory(5000, 0);
    assert(mixedTriggerRuntime.DispatchGameTrigger("return-to-menu", 5000));
    assert(mixedTriggerBackend.loads.size() == 3);
    const auto appOpenId = mixedTriggerRuntime.RequestId("trigger-app-open");
    mixedTriggerRuntime.OnBackendEvent({"trigger-app-open", appOpenId, AndroidAdEventType::Loaded});
    assert(mixedTriggerRuntime.State("trigger-app-open") == AndroidAdState::Showing);
    assert(mixedTriggerBackend.shows.size() == 1);
    const auto bannerId = mixedTriggerRuntime.RequestId("trigger-banner");
    mixedTriggerRuntime.OnBackendEvent({"trigger-banner", bannerId, AndroidAdEventType::Loaded});
    assert(mixedTriggerRuntime.State("trigger-banner") == AndroidAdState::Loaded);
    assert(!mixedTriggerBackend.visibility.empty() &&
           mixedTriggerBackend.visibility.back().first == "trigger-banner" &&
           mixedTriggerBackend.visibility.back().second);
    const auto nativeId = mixedTriggerRuntime.RequestId("trigger-native");
    mixedTriggerRuntime.OnBackendEvent({"trigger-native", nativeId, AndroidAdEventType::Loaded});
    assert(mixedTriggerRuntime.State("trigger-native") == AndroidAdState::Loaded);
    mixedTriggerRuntime.OnBackendEvent({"trigger-app-open", appOpenId, AndroidAdEventType::Shown});
    mixedTriggerRuntime.OnBackendEvent({"trigger-app-open", appOpenId, AndroidAdEventType::ShowFailed,
                                        9, "App Open failed to present"});
    assert(mixedTriggerRuntime.State("trigger-app-open") == AndroidAdState::Idle);
    mixedTriggerRuntime.TickInventory(5999, 1);
    assert(mixedTriggerRuntime.State("trigger-app-open") == AndroidAdState::Idle);
    mixedTriggerRuntime.TickInventory(6000, 1);
    assert(mixedTriggerRuntime.State("trigger-app-open") == AndroidAdState::Loading);

    // Persistent presentation failures destroy the failed view and enter retry backoff.
    FakeBackend persistentFailureBackend; FakeEvents persistentFailureEvents;
    AndroidAdsRuntime persistentFailureRuntime(persistentFailureBackend, persistentFailureEvents);
    auto failedNative = unit("failed-native", AndroidAdFormat::Native);
    failedNative.retryBaseDelayMs = 100;
    assert(persistentFailureRuntime.Configure({failedNative}));
    persistentFailureRuntime.SetConsentAndSdkReady(true, true);
    persistentFailureRuntime.TickInventory(1000, 1);
    const auto failedNativeId = persistentFailureRuntime.RequestId("failed-native");
    persistentFailureRuntime.OnBackendEvent({"failed-native", failedNativeId, AndroidAdEventType::Loaded});
    assert(persistentFailureRuntime.Show("failed-native"));
    persistentFailureRuntime.OnBackendEvent({"failed-native", failedNativeId, AndroidAdEventType::ShowFailed,
                                               10, "Native view presentation failed"});
    assert(persistentFailureRuntime.State("failed-native") == AndroidAdState::Idle);
    persistentFailureRuntime.TickInventory(1099, 1);
    assert(persistentFailureBackend.loads.size() == 1);
    persistentFailureRuntime.TickInventory(1100, 1);
    assert(persistentFailureRuntime.State("failed-native") == AndroidAdState::Loading);
    assert(persistentFailureBackend.loads.size() == 2);

    // Invalid or unsafe interstitial triggers fail configuration rather than silently becoming inert.
    FakeBackend invalidTriggerBackend; FakeEvents invalidTriggerEvents;
    AndroidAdsRuntime invalidTriggerRuntime(invalidTriggerBackend, invalidTriggerEvents);
    auto unsafeTriggerUnit = unit("unsafe-trigger", AndroidAdFormat::Interstitial);
    unsafeTriggerUnit.trigger = "combat-start";
    assert(!invalidTriggerRuntime.Configure({unsafeTriggerUnit}));
    auto zeroCapUnit = unit("zero-cap", AndroidAdFormat::Interstitial);
    zeroCapUnit.maxInterstitialPresentationsPerSession = 0;
    assert(!invalidTriggerRuntime.Configure({zeroCapUnit}));

    // Per-unit session cap blocks further presentation after the configured maximum.
    FakeBackend cappedBackend; FakeEvents cappedEvents;
    AndroidAdsRuntime cappedRuntime(cappedBackend, cappedEvents);
    auto cappedUnit = unit("capped-ad", AndroidAdFormat::Interstitial);
    cappedUnit.maxInterstitialPresentationsPerSession = 1;
    assert(cappedRuntime.Configure({cappedUnit}));
    cappedRuntime.SetConsentAndSdkReady(true, true);
    assert(cappedRuntime.DispatchGameTrigger("level-complete", 1000));
    const auto cappedRequest = cappedRuntime.RequestId("capped-ad");
    cappedRuntime.OnBackendEvent({"capped-ad", cappedRequest, AndroidAdEventType::Loaded});
    cappedRuntime.OnBackendEvent({"capped-ad", cappedRequest, AndroidAdEventType::Shown});
    cappedRuntime.OnBackendEvent({"capped-ad", cappedRequest, AndroidAdEventType::Dismissed});
    assert(cappedRuntime.State("capped-ad") == AndroidAdState::Idle);
    assert(cappedRuntime.DispatchGameTrigger("level-complete", 130000)); // Recognized, but capped. 
    assert(cappedBackend.shows.size() == 1);

    // Stale callbacks cannot mutate a newer request.
    assert(runtime.Load("interstitial"));
    const auto oldId = runtime.RequestId("interstitial");
    runtime.OnBackendEvent({"interstitial", oldId, AndroidAdEventType::Loaded});
    assert(runtime.State("interstitial") == AndroidAdState::Loaded);
    assert(runtime.DispatchGameTrigger("level-complete", 1000));
    assert(runtime.State("interstitial") == AndroidAdState::Showing);
    runtime.OnBackendEvent({"interstitial", oldId, AndroidAdEventType::Dismissed});
    assert(runtime.State("interstitial") == AndroidAdState::Loading); // Dismissal preloads a replacement.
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

    // C ABI contract test only: construct the host event payload directly and
    // verify Level 6 conversion. This does not invoke JNI, Java, or a JavaVM.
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

    // C ABI diagnostic mapping test only. The raw payload is constructed here;
    // the Java-to-native JNI transport and callback registration are not exercised.
    FakeBackend diagnosticBackend;
    FakeEvents diagnosticEvents;
    AndroidAdsRuntime diagnosticRuntime(diagnosticBackend, diagnosticEvents);
    assert(diagnosticRuntime.Configure({
        unit("diagnostic-unit", AndroidAdFormat::Interstitial)}));
    auto sendSdkDiagnostic = [&](std::uint32_t type, std::uint64_t attempt,
                                 std::int32_t error, std::int32_t latency,
                                 const char* component, const char* message) {
        GpAndroidAdEventV1 diagnostic{};
        diagnostic.struct_size = sizeof(diagnostic);
        diagnostic.event_type = type;
        diagnostic.request_id = attempt;
        diagnostic.error_code = error;
        diagnostic.reward_amount = latency;
        const bool adapterEvent = type == GP_ANDROID_ADS_ADAPTER_STATUS;
        std::strncpy(diagnostic.unit_key, adapterEvent ? component : "__gplatform_sdk__",
                     sizeof(diagnostic.unit_key) - 1);
        if (!adapterEvent)
            std::strncpy(diagnostic.reward_item, component, sizeof(diagnostic.reward_item) - 1);
        std::strncpy(diagnostic.message, message, sizeof(diagnostic.message) - 1);
        diagnosticRuntime.OnHostEvent(diagnostic);
    };
    sendSdkDiagnostic(GP_ANDROID_ADS_SDK_INIT_STARTED, 1, 0, 0, "GMA",
                      "Initialization attempt started.");
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::Initializing);
    sendSdkDiagnostic(GP_ANDROID_ADS_SDK_INIT_FAILED, 1, -1, 0, "GMA",
                      "Initialization attempt failed: transient initialization exception");
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::Failed);
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Sdk);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::SdkInitialization);
    assert(diagnosticEvents.diagnostics.back().requestId == 1);
    assert(diagnosticEvents.diagnostics.back().retryable);
    assert(!diagnosticEvents.diagnostics.back().consentAllowed);
    assert(diagnosticRuntime.SdkInitializationState() ==
           AndroidAdsInitializationState::Failed);
    sendSdkDiagnostic(GP_ANDROID_ADS_SDK_RETRY_SCHEDULED, 1, -1, 0, "GMA",
                      "retry_after_ms=1000; transient initialization exception");
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::RetryScheduled);
    assert(diagnosticEvents.diagnostics.back().retryAfterMs == 1000);
    assert(diagnosticRuntime.SdkInitializationState() ==
           AndroidAdsInitializationState::RetryScheduled);
    sendSdkDiagnostic(GP_ANDROID_ADS_SDK_INIT_STARTED, 2, 0, 0, "GMA",
                      "Second initialization attempt started.");
    sendSdkDiagnostic(GP_ANDROID_ADS_ADAPTER_STATUS, 2, 1, 84, "SampleMediationAdapter",
                      "state=FAILED; adapter initialization rejected.");
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::ComponentFailed);
    assert(diagnosticEvents.diagnostics.back().component == "SampleMediationAdapter");
    assert(diagnosticEvents.diagnostics.back().latencyMs == 84);
    sendSdkDiagnostic(GP_ANDROID_ADS_SDK_INIT_COMPLETED, 2, 0, 215, "GMA",
                      "Initialization callback completed; total_latency_ms=215");
    assert(diagnosticEvents.diagnostics.back().state == AndroidAdsInitializationState::Ready);
    assert(diagnosticEvents.diagnostics.back().latencyMs == 215);
    assert(diagnosticRuntime.SdkInitializationState() == AndroidAdsInitializationState::Ready);
    sendSdkDiagnostic(GP_ANDROID_ADS_ADAPTER_STATUS, 3, 7, 0, "UMP/ConsentInfoUpdate",
                      "state=FAILED; consent information update failed.");
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Consent);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::ConsentUpdate);
    sendSdkDiagnostic(GP_ANDROID_ADS_ADAPTER_STATUS, 3, 8, 0, "UMP/ConsentForm",
                      "state=FAILED; consent form failed.");
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Consent);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::ConsentForm);
    sendSdkDiagnostic(GP_ANDROID_ADS_ADAPTER_STATUS, 3, 9, 0, "UMP/PrivacyOptions",
                      "state=FAILED; privacy options form failed.");
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Consent);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::PrivacyOptions);
    sendSdkDiagnostic(GP_ANDROID_ADS_ADAPTER_STATUS, 2, 1, 31, "SecondaryAdapter",
                      "state=FAILED; secondary adapter failed after core initialization.");
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::ComponentFailed);
    assert(diagnosticRuntime.SdkInitializationState() == AndroidAdsInitializationState::Ready);
    assert(diagnosticRuntime.InitializationDiagnostics().size() == 10);
    assert(diagnosticEvents.diagnostics.size() == 10);
    GpAndroidAdEventV1 privacyFailure{};
    privacyFailure.struct_size = sizeof(privacyFailure);
    privacyFailure.event_type = GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED;
    privacyFailure.error_code = 12;
    std::strncpy(privacyFailure.unit_key, "__gplatform_privacy__",
                 sizeof(privacyFailure.unit_key) - 1);
    std::strncpy(privacyFailure.message, "UMP privacy form unavailable.",
                 sizeof(privacyFailure.message) - 1);
    diagnosticRuntime.OnHostEvent(privacyFailure);
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Consent);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::PrivacyOptions);
    assert(diagnosticEvents.diagnostics.back().errorCode == 12);

    // Unit-specific load failures are retained as component diagnostics as well.
    diagnosticRuntime.SetConsentAndSdkReady(true, true);
    assert(diagnosticRuntime.Load("diagnostic-unit"));
    GpAndroidAdEventV1 unitFailure{};
    unitFailure.struct_size = sizeof(unitFailure);
    unitFailure.event_type = GP_ANDROID_AD_LOAD_FAILED;
    unitFailure.request_id = diagnosticRuntime.RequestId("diagnostic-unit");
    unitFailure.error_code = 3;
    std::strncpy(unitFailure.unit_key, "diagnostic-unit", sizeof(unitFailure.unit_key) - 1);
    std::strncpy(unitFailure.message, "No fill from ad network.", sizeof(unitFailure.message) - 1);
    diagnosticRuntime.OnHostEvent(unitFailure);
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::ComponentFailed);
    assert(diagnosticEvents.diagnostics.back().component == "diagnostic-unit");
    assert(diagnosticEvents.diagnostics.back().errorCode == 3);
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Network);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::Load);
    assert(diagnosticEvents.diagnostics.back().unitKey == "diagnostic-unit");
    assert(diagnosticEvents.diagnostics.back().requestId != 0);
    assert(diagnosticEvents.diagnostics.back().retryable);
    assert(diagnosticEvents.diagnostics.back().sdkInitialized);

    // Presentation failures are attributed to the current unit/request as well.
    assert(diagnosticRuntime.Load("diagnostic-unit"));
    const auto showFailureRequest = diagnosticRuntime.RequestId("diagnostic-unit");
    diagnosticRuntime.OnBackendEvent({"diagnostic-unit", showFailureRequest,
                                      AndroidAdEventType::Loaded});
    assert(diagnosticRuntime.Show("diagnostic-unit"));
    GpAndroidAdEventV1 showFailure{};
    showFailure.struct_size = sizeof(showFailure);
    showFailure.event_type = GP_ANDROID_AD_SHOW_FAILED;
    showFailure.request_id = showFailureRequest;
    showFailure.error_code = 7;
    std::strncpy(showFailure.unit_key, "diagnostic-unit", sizeof(showFailure.unit_key) - 1);
    std::strncpy(showFailure.message, "Ad presentation failed.", sizeof(showFailure.message) - 1);
    diagnosticRuntime.OnHostEvent(showFailure);
    assert(diagnosticEvents.diagnostics.back().state ==
           AndroidAdsInitializationState::ComponentFailed);
    assert(diagnosticEvents.diagnostics.back().component == "diagnostic-unit");
    assert(diagnosticEvents.diagnostics.back().errorCode == 7);
    assert(diagnosticEvents.diagnostics.back().domain == AndroidAdsErrorDomain::Presentation);
    assert(diagnosticEvents.diagnostics.back().operation == AndroidAdsOperation::Show);
    assert(diagnosticEvents.diagnostics.back().unitKey == "diagnostic-unit");
    assert(diagnosticEvents.diagnostics.back().requestId == showFailureRequest);
    assert(!diagnosticEvents.diagnostics.back().retryable);
    // The Level 6 game-facing facade exposes load/readiness/show/cancel/privacy
    // while the runtime event sink remains the single callback delivery path.
    FakeBackend gameBackend;
    FakeEvents gameEvents;
    AndroidAdsRuntime gameRuntime(gameBackend, gameEvents);
    assert(gameRuntime.Configure({
        unit("game-reward", AndroidAdFormat::Rewarded),
        unit("game-banner", AndroidAdFormat::Banner)}));
    gameRuntime.SetConsentAndSdkReady(true, true);
    AndroidGameAds gameAds(gameRuntime);
    assert(gameAds.CanRequestAds());
    assert(gameAds.Load("game-reward"));
    const auto cancelledRequest = gameRuntime.RequestId("game-reward");
    assert(!gameAds.IsReady("game-reward"));
    assert(gameAds.Cancel("game-reward"));
    assert(gameRuntime.State("game-reward") == AndroidAdState::Idle);
    assert(gameEvents.received.back().type == AndroidAdEventType::Cancelled);
    assert(gameEvents.received.back().requestId == cancelledRequest);
    gameRuntime.OnBackendEvent({"game-reward", cancelledRequest, AndroidAdEventType::Loaded});
    assert(!gameAds.IsReady("game-reward")); // Cancelled callbacks cannot resurrect inventory.
    assert(gameAds.Load("game-reward"));
    const auto activeGameRequest = gameRuntime.RequestId("game-reward");
    assert(activeGameRequest > cancelledRequest);
    gameRuntime.OnBackendEvent({"game-reward", activeGameRequest, AndroidAdEventType::Loaded});
    assert(gameAds.IsReady("game-reward"));
    assert(gameAds.Show("game-reward"));
    gameRuntime.OnBackendEvent({"game-reward", activeGameRequest, AndroidAdEventType::Shown});
    gameRuntime.OnBackendEvent({"game-reward", activeGameRequest, AndroidAdEventType::RewardEarned,
                                0, {}, "coins", 25});
    assert(gameEvents.received.back().type == AndroidAdEventType::RewardEarned);
    assert(gameEvents.received.back().rewardItem == "coins");
    assert(gameEvents.received.back().rewardAmount == 25);
    assert(!gameAds.Cancel("game-reward")); // A visible reward presentation is not cancellable as a load.
    assert(gameAds.RequestPrivacyOptions());
    assert(gameBackend.privacyRequests == 1);


    // A rewarded presentation closed without a validated reward is diagnosable.
    FakeBackend missingRewardBackend; FakeEvents missingRewardEvents;
    AndroidAdsRuntime missingRewardRuntime(missingRewardBackend, missingRewardEvents);
    assert(missingRewardRuntime.Configure({unit("missing-reward", AndroidAdFormat::Rewarded)}));
    missingRewardRuntime.SetConsentAndSdkReady(true, true);
    assert(missingRewardRuntime.Load("missing-reward"));
    const auto missingRewardId = missingRewardRuntime.RequestId("missing-reward");
    missingRewardRuntime.OnBackendEvent({"missing-reward", missingRewardId, AndroidAdEventType::Loaded});
    assert(missingRewardRuntime.Show("missing-reward"));
    missingRewardRuntime.OnBackendEvent({"missing-reward", missingRewardId, AndroidAdEventType::Dismissed});
    assert(!missingRewardEvents.diagnostics.empty());
    assert(missingRewardEvents.diagnostics.back().component == "RewardCallback");
    assert(missingRewardEvents.diagnostics.back().requestId == missingRewardId);
    assert(!missingRewardEvents.diagnostics.back().retryable);

    // Inventory preloading is priority ordered and bounded per tick.
    FakeBackend inventoryBackend; FakeEvents inventoryEvents;
    AndroidAdsRuntime inventoryRuntime(inventoryBackend, inventoryEvents);
    auto lowPriority = unit("inventory-low", AndroidAdFormat::Rewarded);
    lowPriority.preloadPriority = 1;
    auto highPriority = unit("inventory-high", AndroidAdFormat::Rewarded);
    highPriority.preloadPriority = 9;
    highPriority.loadedAdTtlMs = 5000;
    highPriority.maxLoadRequestsPerSession = 3;
    assert(inventoryRuntime.Configure({lowPriority, highPriority}));
    inventoryRuntime.SetConsentAndSdkReady(true, true);
    inventoryRuntime.TickInventory(100, 1);
    assert(inventoryBackend.loads.size() == 1);
    assert(std::get<0>(inventoryBackend.loads.back()) == "inventory-high");
    const auto highId = inventoryRuntime.RequestId("inventory-high");
    inventoryRuntime.OnBackendEvent({"inventory-high", highId, AndroidAdEventType::Loaded});
    inventoryRuntime.TickInventory(200, 2);
    assert(inventoryBackend.loads.size() == 2);
    assert(std::get<0>(inventoryBackend.loads.back()) == "inventory-low");
    inventoryRuntime.OnBackendEvent({"inventory-low", inventoryRuntime.RequestId("inventory-low"),
                                     AndroidAdEventType::Loaded});
    inventoryRuntime.TickInventory(5099, 2);
    assert(inventoryBackend.loads.size() == 2);
    inventoryRuntime.TickInventory(5100, 2);
    assert(inventoryBackend.loads.size() == 3);
    assert(std::get<0>(inventoryBackend.loads.back()) == "inventory-high");
    assert(inventoryRuntime.RequestId("inventory-high") > highId);

    // No-fill/load failures use capped exponential backoff and a hard request budget.
    FakeBackend retryBackend; FakeEvents retryEvents;
    AndroidAdsRuntime retryRuntime(retryBackend, retryEvents);
    auto retryUnit = unit("retry-unit", AndroidAdFormat::Rewarded);
    retryUnit.retryBaseDelayMs = 100;
    retryUnit.retryMaxDelayMs = 250;
    retryUnit.maxLoadAttempts = 3;
    retryUnit.maxLoadRequestsPerSession = 3;
    assert(retryRuntime.Configure({retryUnit}));
    retryRuntime.SetConsentAndSdkReady(true, true);
    retryRuntime.TickInventory(1000, 1);
    auto retryId = retryRuntime.RequestId("retry-unit");
    retryRuntime.OnBackendEvent({"retry-unit", retryId, AndroidAdEventType::LoadFailed, 3,
                                 "No fill"});
    assert(!retryRuntime.Load("retry-unit")); // Manual calls cannot bypass No Fill backoff.
    retryRuntime.TickInventory(1099, 1);
    assert(retryBackend.loads.size() == 1);
    retryRuntime.TickInventory(1100, 1);
    assert(retryBackend.loads.size() == 2);
    retryId = retryRuntime.RequestId("retry-unit");
    retryRuntime.OnBackendEvent({"retry-unit", retryId, AndroidAdEventType::LoadFailed, 3,
                                 "No fill"});
    retryRuntime.TickInventory(1299, 1);
    assert(retryBackend.loads.size() == 2);
    retryRuntime.TickInventory(1300, 1);
    assert(retryBackend.loads.size() == 3);
    retryId = retryRuntime.RequestId("retry-unit");
    retryRuntime.OnBackendEvent({"retry-unit", retryId, AndroidAdEventType::LoadFailed, 3,
                                 "No fill"});
    retryRuntime.TickInventory(10000, 1);
    assert(retryBackend.loads.size() == 3); // Attempt and per-session budgets stop the loop.

    // Per-unit frequency caps apply to rewarded and other directly presented formats.
    FakeBackend frequencyBackend; FakeEvents frequencyEvents;
    AndroidAdsRuntime frequencyRuntime(frequencyBackend, frequencyEvents);
    auto cappedReward = unit("frequency-reward", AndroidAdFormat::Rewarded);
    cappedReward.maxPresentationsPerSession = 1;
    cappedReward.minimumPresentationIntervalMs = 500;
    assert(frequencyRuntime.Configure({cappedReward}));
    frequencyRuntime.SetConsentAndSdkReady(true, true);
    frequencyRuntime.TickInventory(20000, 1);
    auto frequencyId = frequencyRuntime.RequestId("frequency-reward");
    frequencyRuntime.OnBackendEvent({"frequency-reward", frequencyId, AndroidAdEventType::Loaded});
    assert(frequencyRuntime.Show("frequency-reward"));
    frequencyRuntime.OnBackendEvent({"frequency-reward", frequencyId, AndroidAdEventType::Shown});
    frequencyRuntime.OnBackendEvent({"frequency-reward", frequencyId, AndroidAdEventType::Dismissed});
    // Rewarded inventory is replenished automatically after dismissal.
    frequencyId = frequencyRuntime.RequestId("frequency-reward");
    assert(frequencyRuntime.State("frequency-reward") == AndroidAdState::Loading);
    frequencyRuntime.OnBackendEvent({"frequency-reward", frequencyId, AndroidAdEventType::Loaded});
    assert(!frequencyRuntime.Show("frequency-reward"));
    assert(frequencyBackend.shows.size() == 1);

    // The cap is counted only after the SDK confirms SHOWN, and interval-only
    // policies reopen when the monotonic presentation interval has elapsed.
    FakeBackend intervalBackend; FakeEvents intervalEvents;
    AndroidAdsRuntime intervalRuntime(intervalBackend, intervalEvents);
    auto spacedReward = unit("spaced-reward", AndroidAdFormat::Rewarded);
    spacedReward.minimumPresentationIntervalMs = 500;
    assert(intervalRuntime.Configure({spacedReward}));
    intervalRuntime.SetConsentAndSdkReady(true, true);
    intervalRuntime.TickInventory(30000, 1);
    auto spacedId = intervalRuntime.RequestId("spaced-reward");
    intervalRuntime.OnBackendEvent({"spaced-reward", spacedId, AndroidAdEventType::Loaded});
    assert(intervalRuntime.Show("spaced-reward"));
    intervalRuntime.OnBackendEvent({"spaced-reward", spacedId, AndroidAdEventType::Shown});
    intervalRuntime.OnBackendEvent({"spaced-reward", spacedId, AndroidAdEventType::Dismissed});
    spacedId = intervalRuntime.RequestId("spaced-reward");
    assert(intervalRuntime.State("spaced-reward") == AndroidAdState::Loading);
    intervalRuntime.OnBackendEvent({"spaced-reward", spacedId, AndroidAdEventType::Loaded});
    intervalRuntime.TickInventory(30500, 0);
    assert(intervalRuntime.Show("spaced-reward"));
    assert(intervalBackend.shows.size() == 2);

    return 0;
}
