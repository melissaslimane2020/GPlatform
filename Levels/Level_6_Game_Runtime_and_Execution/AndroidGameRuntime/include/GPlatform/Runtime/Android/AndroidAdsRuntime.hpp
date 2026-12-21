#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <tuple>
#include <GPlatform/Runtime/Android/AndroidGameSessionApi.h>
#include <utility>
#include <vector>

namespace GPlatform::Runtime::Android {

enum class AndroidAdFormat : std::uint8_t {
    Banner, AdaptiveBanner, Interstitial, Rewarded, RewardedInterstitial, Native, AppOpen
};

enum class AndroidAdState : std::uint8_t {
    Unconfigured, Idle, Loading, Loaded, Showing, Failed, Destroyed
};

enum class AndroidAdEventType : std::uint8_t {
    Loaded, LoadFailed, Shown, Impression, Clicked, Dismissed, ShowFailed, RewardEarned,
    Cancelled = 16 // Local Level 6 cancellation; never accepted from the Java host ABI.
};

enum class AndroidAdsInitializationState : std::uint8_t {
    Unknown, Initializing, Ready, Failed, RetryScheduled, AdapterStatus, ComponentFailed
};

enum class AndroidAdsErrorDomain : std::uint8_t { None, Consent, Sdk, Adapter, Network, Presentation, Runtime };
enum class AndroidAdsOperation : std::uint8_t {
    Unknown, ConsentUpdate, ConsentForm, SdkInitialization, AdapterInitialization,
    Load, Show, PrivacyOptions, InventoryExpiry, Runtime
};

struct AndroidAdsDiagnostic final {
    AndroidAdsInitializationState state{AndroidAdsInitializationState::Unknown};
    AndroidAdsErrorDomain domain{AndroidAdsErrorDomain::None};
    AndroidAdsOperation operation{AndroidAdsOperation::Unknown};
    std::uint32_t attempt{};
    std::int32_t latencyMs{};
    std::int32_t retryAfterMs{};
    std::int32_t errorCode{};
    std::string unitKey;
    std::uint64_t requestId{};
    std::uint64_t timestampMs{};
    bool retryable{};
    bool consentAllowed{};
    bool sdkInitialized{};
    std::string component;
    std::string message;
};

struct AndroidAdUnit final {
    std::string key;
    AndroidAdFormat format{AndroidAdFormat::Banner};
    std::string rewardItem;
    std::int32_t rewardAmount{};
    std::string placement;
    std::string trigger;
    bool enabled{true};
    std::uint32_t maxInterstitialPresentationsPerSession{8};
    std::uint64_t interstitialMinimumIntervalMs{120000};
    bool autoReloadInterstitial{true};
    std::int32_t preloadPriority{0};
    std::uint32_t maxLoadRequestsPerSession{24};
    std::uint32_t maxLoadAttempts{5};
    std::uint64_t retryBaseDelayMs{1000};
    std::uint64_t retryMaxDelayMs{60000};
    std::uint64_t loadedAdTtlMs{3600000};
    std::uint64_t minimumRequestIntervalMs{0};
    // Zero disables the optional per-unit presentation cap/spacing policy.
    std::uint32_t maxPresentationsPerSession{0};
    std::uint64_t minimumPresentationIntervalMs{0};
};

struct AndroidAdEvent final {
    std::string key;
    std::uint64_t requestId{};
    AndroidAdEventType type{AndroidAdEventType::LoadFailed};
    std::int32_t errorCode{};
    std::string message;
    std::string rewardItem;
    std::int32_t rewardAmount{};
};

class IAndroidAdsBackend {
public:
    virtual ~IAndroidAdsBackend() = default;
    [[nodiscard]] virtual bool IsReady() const noexcept { return true; }
    [[nodiscard]] virtual bool Load(std::string_view key, AndroidAdFormat format,
                                    std::uint64_t requestId) noexcept = 0;
    [[nodiscard]] virtual bool Show(std::string_view key, AndroidAdFormat format,
                                    std::uint64_t requestId) noexcept = 0;
    virtual void SetPersistentAdVisible(std::string_view key, bool visible) noexcept = 0;
    virtual void SetForeground(bool foreground) noexcept { (void)foreground; }
    virtual void Destroy(std::string_view key) noexcept = 0;
    virtual void DestroyAll() noexcept = 0;
    [[nodiscard]] virtual bool RequestPrivacyOptions() noexcept { return false; }
    [[nodiscard]] virtual bool PrivacyOptionsAvailable() const noexcept { return false; }
    [[nodiscard]] virtual bool SetCurrentGameScreen(std::string_view) noexcept { return false; }
};

class IAndroidAdsEvents {
public:
    virtual ~IAndroidAdsEvents() = default;
    virtual void OnAdEvent(const AndroidAdEvent& event) noexcept = 0;
    virtual void OnAdsDiagnostic(const AndroidAdsDiagnostic&) noexcept {}
    virtual void OnPrivacyOptionsResult(bool, std::string_view) noexcept {}
};

/**
 * Level 6 owner of ad request and presentation lifecycle.
 *
 * SDK calls are delegated to the Android Java backend. No request is issued until
 * both UMP consent and GMA initialization have been confirmed by the host.
 * All public methods are safe to call from the game/runtime thread; the backend
 * must marshal Android UI work to the Activity main thread.
 */
class AndroidAdsRuntime final {
public:
    AndroidAdsRuntime(IAndroidAdsBackend& backend, IAndroidAdsEvents& events) noexcept
        : backend_(backend), events_(events) {}

    AndroidAdsRuntime(const AndroidAdsRuntime&) = delete;
    AndroidAdsRuntime& operator=(const AndroidAdsRuntime&) = delete;

    [[nodiscard]] bool Configure(std::vector<AndroidAdUnit> units) {
        if (stopped_ || !units_.empty()) return false;
        std::unordered_map<std::string, Entry> staged;
        for (auto& unit : units) {
            if (!unit.enabled) continue;
            const bool rewarded = unit.format == AndroidAdFormat::Rewarded ||
                                  unit.format == AndroidAdFormat::RewardedInterstitial;
            const bool invalidInterstitial = unit.format == AndroidAdFormat::Interstitial &&
                (!IsSafeInterstitialTransition(unit.trigger) ||
                 unit.maxInterstitialPresentationsPerSession == 0);
            if (unit.key.empty() || unit.key.size() > 96 ||
                (rewarded && (unit.rewardItem.empty() || unit.rewardAmount <= 0)) ||
                invalidInterstitial || staged.find(unit.key) != staged.end()) return false;
            Entry entry;
            entry.unit = std::move(unit);
            entry.state = AndroidAdState::Idle;
            const std::string mapKey = entry.unit.key;
            staged.emplace(mapKey, std::move(entry));
        }
        if (staged.empty()) return false;
        units_.swap(staged);
        return true;
    }

    void SetConsentAndSdkReady(bool consentAllowed, bool sdkInitialized) noexcept {
        const bool wasReady = !stopped_ && consentAllowed_ && sdkInitialized_;
        consentAllowed_ = consentAllowed;
        sdkInitialized_ = sdkInitialized;
        if (!CanRequestAds() && wasReady) {
            for (auto& pair : units_) {
                auto& entry = pair.second;
                if (entry.state == AndroidAdState::Loading ||
                    entry.state == AndroidAdState::Loaded ||
                    entry.state == AndroidAdState::Showing) {
                    backend_.Destroy(pair.first);
                    entry.state = AndroidAdState::Idle;
                    entry.rewardDelivered = false;
                }
            }
        }
    }

    /** Updates the active game screen so Level 2 can apply the configured banner allow-list. */
    [[nodiscard]] bool SetCurrentGameScreen(std::string_view screenId) noexcept {
        if (stopped_ || screenId.size() > 128 ||
            (!screenId.empty() && (screenId.front() == ' ' || screenId.back() == ' '))) return false;
        for (const unsigned char ch : screenId) {
            const bool alphaNumeric = (ch >= 'A' && ch <= 'Z') ||
                                      (ch >= 'a' && ch <= 'z') ||
                                      (ch >= '0' && ch <= '9');
            if (!alphaNumeric && ch != ' ' && ch != '_' && ch != '.' &&
                ch != ':' && ch != '/' && ch != '-') return false;
        }
        return backend_.SetCurrentGameScreen(screenId);
    }

    /** Requests the publisher privacy form from a game settings/privacy menu. */
    [[nodiscard]] bool ShowPrivacyOptionsForm() noexcept {
        if (stopped_ || !foreground_) return false;
        return backend_.RequestPrivacyOptions();
    }

    /** True only when the current UMP update requires a publisher privacy-options entry point. */
    [[nodiscard]] bool PrivacyOptionsAvailable() const noexcept {
        return !stopped_ && foreground_ && backend_.PrivacyOptionsAvailable();
    }

    [[nodiscard]] bool CanRequestAds() const noexcept {
        return !stopped_ && consentAllowed_ && sdkInitialized_ && backend_.IsReady();
    }

    [[nodiscard]] bool Load(std::string_view key) noexcept {
        RefreshHostGate();
        Entry* entry = Find(key);
        if (!entry || !CanRequestAds() || !foreground_ ||
            entry->state == AndroidAdState::Loading ||
            entry->state == AndroidAdState::Loaded ||
            entry->state == AndroidAdState::Showing) return false;
        return LoadEntry(*entry);
    }

    [[nodiscard]] bool Show(std::string_view key) noexcept {
        RefreshHostGate();
        Entry* entry = Find(key);
        if (entry && entry->unit.format == AndroidAdFormat::Interstitial) return false;
        if (!entry || !CanRequestAds() || !foreground_ ||
            entry->state != AndroidAdState::Loaded ||
            !CanPresentWithinFrequencyCaps(*entry, lastObservedTimeMs_)) return false;
        if (!backend_.Show(key, entry->unit.format, entry->requestId)) {
            entry->state = AndroidAdState::Failed;
            Emit(*entry, AndroidAdEventType::ShowFailed, -1, "Android ad backend rejected show.");
            return false;
        }
        if (IsPersistent(entry->unit.format)) {
            entry->state = AndroidAdState::Showing;
        } else {
            entry->state = AndroidAdState::Showing;
        }
        return true;
    }

    /** Cancels an outstanding load or loaded inventory and invalidates its callbacks. */
    [[nodiscard]] bool Cancel(std::string_view key) noexcept {
        Entry* entry = Find(key);
        if (!entry || stopped_ || entry->state == AndroidAdState::Idle ||
            entry->state == AndroidAdState::Unconfigured ||
            entry->state == AndroidAdState::Destroyed ||
            entry->state == AndroidAdState::Showing) return false;
        const auto cancelledRequestId = entry->requestId;
        backend_.Destroy(key);
        entry->state = AndroidAdState::Idle;
        entry->pendingSafeShow = false;
        entry->pendingSafeShowDeadlineMs = 0;
        entry->rewardDelivered = false;
        events_.OnAdEvent(AndroidAdEvent{entry->unit.key, cancelledRequestId,
            AndroidAdEventType::Cancelled, 0, "Ad request cancelled by the game.", {}, 0});
        return true;
    }

    /** Dispatch configured placements at a safe gameplay transition.
     * Persistent formats are loaded into their host-owned views; App Open and
     * Interstitial are presented only while the transition grace window is valid.
     */
    [[nodiscard]] bool DispatchGameTrigger(std::string_view trigger, std::uint64_t nowMs) noexcept {
        RefreshHostGate();
        if (stopped_ || !foreground_ || !CanRequestAds() || !IsSafeInterstitialTransition(trigger)) return false;
        lastObservedTimeMs_ = std::max(lastObservedTimeMs_, nowMs);
        bool matched = false;
        for (auto& pair : units_) {
            auto& entry = pair.second;
            if (entry.unit.trigger != trigger) continue;
            const auto format = entry.unit.format;
            if (format == AndroidAdFormat::Rewarded || format == AndroidAdFormat::RewardedInterstitial)
                continue; // Rewarded inventory is explicitly game-requested, never trigger-autoplayed.
            matched = true;
            if (format == AndroidAdFormat::Interstitial && !CanPresentInterstitial(entry, nowMs)) continue;
            if (format == AndroidAdFormat::AppOpen &&
                !CanPresentWithinFrequencyCaps(entry, nowMs)) continue;
            if (IsPersistent(format)) {
                if (entry.state == AndroidAdState::Idle || entry.state == AndroidAdState::Failed)
                    (void)LoadEntry(entry, nowMs);
                continue;
            }
            if (entry.state == AndroidAdState::Loaded) {
                if (format == AndroidAdFormat::Interstitial) (void)ShowInterstitialEntry(entry, nowMs);
                else if (format == AndroidAdFormat::AppOpen) (void)ShowEntry(entry, nowMs);
            } else if (entry.state == AndroidAdState::Idle || entry.state == AndroidAdState::Failed) {
                entry.pendingSafeShow = true;
                entry.pendingSafeShowDeadlineMs =
                    nowMs > std::numeric_limits<std::uint64_t>::max() - kTransitionGraceMs
                        ? std::numeric_limits<std::uint64_t>::max() : nowMs + kTransitionGraceMs;
                (void)LoadEntry(entry, nowMs);
            }
        }
        return matched;
    }

    void TickInterstitialPolicy(std::uint64_t nowMs, std::size_t maxNewRequests = 2) noexcept {
        TickInventory(nowMs, maxNewRequests);
        for (auto& pair : units_) {
            auto& entry = pair.second;
            if (entry.pendingSafeShow && nowMs > entry.pendingSafeShowDeadlineMs)
                entry.pendingSafeShow = false;
        }
    }

    /** Preloads and replenishes inventory in priority order using a monotonic clock. */
    void TickInventory(std::uint64_t nowMs, std::size_t maxNewRequests = 2) noexcept {
        nowMs = std::max(nowMs, lastInventoryTickMs_);
        lastInventoryTickMs_ = nowMs;
        lastObservedTimeMs_ = std::max(lastObservedTimeMs_, nowMs);
        if (!CanRequestAds() || !foreground_ || stopped_ || maxNewRequests == 0) return;
        std::vector<Entry*> candidates;
        candidates.reserve(units_.size());
        for (auto& pair : units_) {
            auto& entry = pair.second;
            if (entry.state == AndroidAdState::Loaded && entry.unit.loadedAdTtlMs > 0 &&
                nowMs >= entry.loadedAtMs && nowMs - entry.loadedAtMs >= entry.unit.loadedAdTtlMs) {
                backend_.Destroy(pair.first);
                entry.state = AndroidAdState::Idle;
                entry.loadedAtMs = 0;
            }
            if ((entry.state == AndroidAdState::Idle || entry.state == AndroidAdState::Failed) &&
                entry.loadRequestsThisSession < entry.unit.maxLoadRequestsPerSession &&
                entry.consecutiveLoadFailures < entry.unit.maxLoadAttempts &&
                nowMs >= entry.nextRetryAtMs &&
                (entry.lastRequestAtMs == 0 || nowMs - entry.lastRequestAtMs >= entry.unit.minimumRequestIntervalMs))
                candidates.push_back(&entry);
        }
        std::stable_sort(candidates.begin(), candidates.end(), [](const Entry* a, const Entry* b) {
            if (a->unit.preloadPriority != b->unit.preloadPriority)
                return a->unit.preloadPriority > b->unit.preloadPriority;
            return a->lastRequestAtMs < b->lastRequestAtMs;
        });
        for (std::size_t i = 0; i < std::min(maxNewRequests, candidates.size()); ++i)
            (void)LoadEntry(*candidates[i], nowMs);
    }
    void OnLifecycleResume() noexcept {
        if (stopped_) return;
        foreground_ = true;
        backend_.SetForeground(true);
        for (auto& pair : units_) {
            auto& entry = pair.second;
            if (IsPersistent(entry.unit.format) &&
                (entry.state == AndroidAdState::Loaded || entry.state == AndroidAdState::Showing)) {
                backend_.SetPersistentAdVisible(pair.first, true);
            }
        }
    }

    void OnLifecyclePause() noexcept {
        foreground_ = false;
        backend_.SetForeground(false);
        for (auto& pair : units_) {
            if (IsPersistent(pair.second.unit.format)) {
                backend_.SetPersistentAdVisible(pair.first, false);
            }
        }
    }

    void OnLifecycleStop() noexcept {
        OnLifecyclePause();
        for (auto& pair : units_) {
            backend_.Destroy(pair.first);
            pair.second.state = AndroidAdState::Idle;
            pair.second.rewardDelivered = false;
        }
    }

    void OnLifecycleDestroy() noexcept {
        if (stopped_) return;
        backend_.SetForeground(false);
        backend_.DestroyAll();
        for (auto& pair : units_) pair.second.state = AndroidAdState::Destroyed;
        stopped_ = true;
        foreground_ = false;
        consentAllowed_ = false;
        sdkInitialized_ = false;
    }

    void OnBackendEvent(const AndroidAdEvent& event) noexcept {
        Entry* entry = Find(event.key);
        if (!entry || stopped_ || event.requestId == 0 ||
            event.requestId != entry->requestId) return; // Ignore stale SDK callbacks.

        switch (event.type) {
        case AndroidAdEventType::Loaded:
            if (entry->state != AndroidAdState::Loading || !CanRequestAds()) return;
            entry->state = AndroidAdState::Loaded;
            entry->loadedAtMs = std::max(lastInventoryTickMs_, lastObservedTimeMs_);
            entry->consecutiveLoadFailures = 0;
            entry->nextRetryAtMs = 0;
            if (IsPersistent(entry->unit.format)) backend_.SetPersistentAdVisible(event.key, foreground_);
            else if (entry->pendingSafeShow && foreground_ &&
                     lastObservedTimeMs_ <= entry->pendingSafeShowDeadlineMs) {
                if (entry->unit.format == AndroidAdFormat::Interstitial &&
                    CanPresentInterstitial(*entry, lastObservedTimeMs_)) {
                    entry->pendingSafeShow = false;
                    (void)ShowInterstitialEntry(*entry, lastObservedTimeMs_);
                } else if (entry->unit.format == AndroidAdFormat::AppOpen &&
                           CanPresentWithinFrequencyCaps(*entry, lastObservedTimeMs_)) {
                    entry->pendingSafeShow = false;
                    (void)ShowEntry(*entry, lastObservedTimeMs_);
                }
            }
            break;
        case AndroidAdEventType::LoadFailed:
            if (entry->state != AndroidAdState::Loading) return;
            entry->state = AndroidAdState::Failed;
            ScheduleRetry(*entry, std::max(lastInventoryTickMs_, lastObservedTimeMs_));
            break;
        case AndroidAdEventType::Shown:
            if (entry->state != AndroidAdState::Showing) return;
            if (entry->presentationsThisSession < std::numeric_limits<std::uint32_t>::max())
                ++entry->presentationsThisSession;
            entry->lastPresentationAtMs = lastObservedTimeMs_;
            if (entry->unit.format == AndroidAdFormat::Interstitial) {
                ++entry->interstitialPresentationsThisSession;
                lastInterstitialPresentationMs_ = lastObservedTimeMs_;
            }
            break;
        case AndroidAdEventType::Impression:
        case AndroidAdEventType::Clicked:
            if (entry->state != AndroidAdState::Showing &&
                entry->state != AndroidAdState::Loaded) return;
            break;
        case AndroidAdEventType::Dismissed:
        case AndroidAdEventType::ShowFailed:
            if (entry->state != AndroidAdState::Showing) return;
            if (event.type == AndroidAdEventType::Dismissed &&
                (entry->unit.format == AndroidAdFormat::Rewarded ||
                 entry->unit.format == AndroidAdFormat::RewardedInterstitial) &&
                !entry->rewardDelivered) {
                AndroidAdsDiagnostic diagnostic;
                diagnostic.state = AndroidAdsInitializationState::ComponentFailed;
                diagnostic.domain = AndroidAdsErrorDomain::Presentation;
                diagnostic.operation = AndroidAdsOperation::Show;
                diagnostic.unitKey = event.key;
                diagnostic.requestId = event.requestId;
                diagnostic.timestampMs = lastObservedTimeMs_;
                diagnostic.retryable = false;
                diagnostic.consentAllowed = consentAllowed_;
                diagnostic.sdkInitialized = sdkInitialized_;
                diagnostic.component = "RewardCallback";
                diagnostic.message = "Rewarded ad dismissed without a validated reward callback.";
                RecordDiagnostic(std::move(diagnostic));
            }
            if (IsPersistent(entry->unit.format) && event.type == AndroidAdEventType::Dismissed) {
                entry->state = AndroidAdState::Loaded;
                backend_.SetPersistentAdVisible(event.key, foreground_);
            } else {
                entry->state = AndroidAdState::Idle;
                backend_.Destroy(event.key);
                entry->loadedAtMs = 0;
                entry->pendingSafeShow = false;
                if (event.type == AndroidAdEventType::ShowFailed)
                    ScheduleRetry(*entry, lastInventoryTickMs_);
                const bool mayReload =
                    (event.type == AndroidAdEventType::Dismissed || event.type == AndroidAdEventType::ShowFailed) &&
                    (entry->unit.format != AndroidAdFormat::Interstitial || entry->unit.autoReloadInterstitial) &&
                    CanRequestAds() && foreground_ &&
                    (entry->unit.format != AndroidAdFormat::Interstitial ||
                     entry->interstitialPresentationsThisSession < entry->unit.maxInterstitialPresentationsPerSession);
                if (mayReload && event.type == AndroidAdEventType::Dismissed) {
                    entry->nextRetryAtMs = lastInventoryTickMs_;
                    (void)LoadEntry(*entry, lastInventoryTickMs_);
                }
            }
            break;
        case AndroidAdEventType::RewardEarned:
            if ((entry->unit.format != AndroidAdFormat::Rewarded &&
                 entry->unit.format != AndroidAdFormat::RewardedInterstitial) ||
                entry->state != AndroidAdState::Showing || entry->rewardDelivered ||
                event.rewardAmount != entry->unit.rewardAmount ||
                event.rewardItem != entry->unit.rewardItem) return;
            entry->rewardDelivered = true;
            break;
        default:
            return;
        }
        events_.OnAdEvent(event);
    }

    void OnHostEvent(const GpAndroidAdEventV1& raw) noexcept {
        if (raw.struct_size < sizeof(GpAndroidAdEventV1) ||
            raw.event_type < GP_ANDROID_AD_LOADED ||
            raw.event_type > GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED) return;

        if (raw.event_type == GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED ||
            raw.event_type == GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED) {
            if (BoundedText(raw.unit_key, sizeof(raw.unit_key)) != "__gplatform_privacy__") return;
            const bool succeeded = raw.event_type == GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED;
            const std::string message(BoundedText(raw.message, sizeof(raw.message)));
            events_.OnPrivacyOptionsResult(succeeded, message);
            if (!succeeded) {
                AndroidAdsDiagnostic diagnostic;
                diagnostic.state = AndroidAdsInitializationState::ComponentFailed;
                diagnostic.domain = AndroidAdsErrorDomain::Consent;
                diagnostic.operation = AndroidAdsOperation::PrivacyOptions;
                diagnostic.errorCode = raw.error_code;
                diagnostic.requestId = raw.request_id;
                diagnostic.timestampMs = lastObservedTimeMs_;
                diagnostic.retryable = true;
                diagnostic.consentAllowed = consentAllowed_;
                diagnostic.sdkInitialized = sdkInitialized_;
                diagnostic.component = "UMP/PrivacyOptions";
                diagnostic.message = message;
                RecordDiagnostic(std::move(diagnostic));
            }
            return;
        }

        if (raw.event_type >= GP_ANDROID_ADS_SDK_INIT_STARTED &&
            raw.event_type <= GP_ANDROID_ADS_ADAPTER_STATUS) {
            if (raw.request_id == 0) return;
            const bool adapterEvent = raw.event_type == GP_ANDROID_ADS_ADAPTER_STATUS;
            const auto rawUnitKey = BoundedText(raw.unit_key, sizeof(raw.unit_key));
            if (adapterEvent ? rawUnitKey.empty() : rawUnitKey != "__gplatform_sdk__")
                return;
            AndroidAdsDiagnostic diagnostic;
            diagnostic.attempt = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                raw.request_id, std::numeric_limits<std::uint32_t>::max()));
            diagnostic.requestId = raw.request_id;
            diagnostic.timestampMs = lastObservedTimeMs_;
            diagnostic.consentAllowed = consentAllowed_;
            diagnostic.sdkInitialized = sdkInitialized_;
            diagnostic.latencyMs = std::max<std::int32_t>(0, raw.reward_amount);
            diagnostic.errorCode = raw.error_code;
            diagnostic.component = adapterEvent ? std::string(rawUnitKey) :
                std::string(BoundedText(raw.reward_item, sizeof(raw.reward_item)));
            const bool umpComponent = diagnostic.component.rfind("UMP/", 0) == 0;
            const bool exporterComponent = diagnostic.component.rfind("Exporter/", 0) == 0;
            diagnostic.domain = umpComponent ? AndroidAdsErrorDomain::Consent
                : (exporterComponent ? AndroidAdsErrorDomain::Runtime
                                     : (adapterEvent ? AndroidAdsErrorDomain::Adapter
                                                     : AndroidAdsErrorDomain::Sdk));
            const bool privacyOptionsComponent =
                diagnostic.component == "UMP/PrivacyOptions" ||
                diagnostic.component.rfind("UMP/PrivacyOptions/", 0) == 0;
            const bool consentUpdateComponent =
                diagnostic.component == "UMP/ConsentInfoUpdate";
            diagnostic.operation = exporterComponent ? AndroidAdsOperation::Runtime
                : (umpComponent
                    ? (privacyOptionsComponent ? AndroidAdsOperation::PrivacyOptions
                        : (consentUpdateComponent ? AndroidAdsOperation::ConsentUpdate
                                                  : AndroidAdsOperation::ConsentForm))
                    : (adapterEvent ? AndroidAdsOperation::AdapterInitialization
                                    : AndroidAdsOperation::SdkInitialization));
            diagnostic.retryable = raw.event_type == GP_ANDROID_ADS_SDK_INIT_FAILED ||
                raw.event_type == GP_ANDROID_ADS_SDK_RETRY_SCHEDULED ||
                raw.error_code == 3;
            const std::string diagnosticMessage(BoundedText(raw.message, sizeof(raw.message)));
            diagnostic.message = diagnosticMessage;
            switch (raw.event_type) {
            case GP_ANDROID_ADS_SDK_INIT_STARTED:
                diagnostic.state = AndroidAdsInitializationState::Initializing;
                sdkInitializationState_ = diagnostic.state;
                break;
            case GP_ANDROID_ADS_SDK_INIT_COMPLETED:
                diagnostic.state = AndroidAdsInitializationState::Ready;
                sdkInitializationState_ = diagnostic.state;
                break;
            case GP_ANDROID_ADS_SDK_INIT_FAILED:
                diagnostic.state = AndroidAdsInitializationState::Failed;
                sdkInitializationState_ = diagnostic.state;
                break;
            case GP_ANDROID_ADS_SDK_RETRY_SCHEDULED:
                diagnostic.state = AndroidAdsInitializationState::RetryScheduled;
                sdkInitializationState_ = diagnostic.state;
                if (std::sscanf(diagnosticMessage.c_str(), "retry_after_ms=%d",
                                &diagnostic.retryAfterMs) != 1)
                    diagnostic.retryAfterMs = 0;
                break;
            case GP_ANDROID_ADS_ADAPTER_STATUS:
                diagnostic.state = raw.error_code == 0
                    ? AndroidAdsInitializationState::AdapterStatus
                    : AndroidAdsInitializationState::ComponentFailed;
                break;
            default: return;
            }
            RecordDiagnostic(std::move(diagnostic));
            return;
        }

        const auto rawUnitKey = BoundedText(raw.unit_key, sizeof(raw.unit_key));
        if (raw.request_id == 0 || rawUnitKey.empty()) return;
        const AndroidAdEvent event{
            std::string(rawUnitKey), raw.request_id, static_cast<AndroidAdEventType>(raw.event_type),
            raw.error_code, std::string(BoundedText(raw.message, sizeof(raw.message))),
            std::string(BoundedText(raw.reward_item, sizeof(raw.reward_item))), raw.reward_amount};
        const bool unitFailure = event.type == AndroidAdEventType::LoadFailed ||
                                 event.type == AndroidAdEventType::ShowFailed;
        if (unitFailure) {
            Entry* entry = Find(event.key);
            if (!entry || stopped_ || entry->requestId != event.requestId ||
                (event.type == AndroidAdEventType::LoadFailed &&
                 entry->state != AndroidAdState::Loading) ||
                (event.type == AndroidAdEventType::ShowFailed &&
                 entry->state != AndroidAdState::Showing)) return;
        }
        OnBackendEvent(event);
        if (unitFailure) {
            AndroidAdsDiagnostic diagnostic;
            diagnostic.state = AndroidAdsInitializationState::ComponentFailed;
            diagnostic.domain = event.type == AndroidAdEventType::LoadFailed
                ? AndroidAdsErrorDomain::Network : AndroidAdsErrorDomain::Presentation;
            diagnostic.operation = event.type == AndroidAdEventType::LoadFailed
                ? AndroidAdsOperation::Load : AndroidAdsOperation::Show;
            diagnostic.attempt = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                event.requestId, std::numeric_limits<std::uint32_t>::max()));
            diagnostic.requestId = event.requestId;
            diagnostic.unitKey = event.key;
            diagnostic.timestampMs = lastObservedTimeMs_;
            diagnostic.errorCode = event.errorCode;
            diagnostic.retryable = event.type == AndroidAdEventType::LoadFailed;
            diagnostic.consentAllowed = consentAllowed_;
            diagnostic.sdkInitialized = sdkInitialized_;
            diagnostic.component = event.key;
            diagnostic.message = event.message;
            RecordDiagnostic(std::move(diagnostic));
        }
    }

    [[nodiscard]] const std::vector<AndroidAdsDiagnostic>& InitializationDiagnostics() const noexcept {
        return diagnostics_;
    }

    [[nodiscard]] AndroidAdsInitializationState SdkInitializationState() const noexcept {
        return sdkInitializationState_;
    }

    [[nodiscard]] AndroidAdState State(std::string_view key) const noexcept {
        const auto it = units_.find(std::string(key));
        return it == units_.end() ? AndroidAdState::Unconfigured : it->second.state;
    }

    [[nodiscard]] std::uint64_t RequestId(std::string_view key) const noexcept {
        const auto it = units_.find(std::string(key));
        return it == units_.end() ? 0 : it->second.requestId;
    }

private:
    static std::string_view BoundedText(const char* value, std::size_t capacity) noexcept {
        if (!value || capacity == 0) return {};
        const void* terminator = std::memchr(value, '\0', capacity);
        return {value, terminator
            ? static_cast<std::size_t>(static_cast<const char*>(terminator) - value)
            : capacity};
    }

    static constexpr std::size_t kMaxDiagnosticHistory = 128;
    void RecordDiagnostic(AndroidAdsDiagnostic diagnostic) noexcept {
        if (diagnostics_.size() == kMaxDiagnosticHistory) diagnostics_.erase(diagnostics_.begin());
        diagnostics_.push_back(std::move(diagnostic));
        events_.OnAdsDiagnostic(diagnostics_.back());
    }
    static constexpr std::uint64_t kTransitionGraceMs = 10000;
    static constexpr std::uint64_t kDefaultInterstitialMinimumIntervalMs = 120000;
    static bool IsSafeInterstitialTransition(std::string_view trigger) noexcept {
        return trigger == "level-complete" || trigger == "checkpoint-reached" ||
               trigger == "chapter-complete" || trigger == "return-to-menu";
    }
    [[nodiscard]] bool CanPresentWithinFrequencyCaps(const Entry& entry,
                                                       std::uint64_t nowMs) const noexcept {
        if (entry.unit.maxPresentationsPerSession != 0 &&
            entry.presentationsThisSession >= entry.unit.maxPresentationsPerSession) return false;
        if (entry.unit.minimumPresentationIntervalMs != 0 &&
            entry.presentationsThisSession != 0 &&
            (nowMs < entry.lastPresentationAtMs ||
             nowMs - entry.lastPresentationAtMs < entry.unit.minimumPresentationIntervalMs))
            return false;
        return true;
    }
    [[nodiscard]] bool CanPresentInterstitial(const Entry& entry, std::uint64_t nowMs) const noexcept {
        if (entry.unit.format != AndroidAdFormat::Interstitial ||
            entry.interstitialPresentationsThisSession >= entry.unit.maxInterstitialPresentationsPerSession ||
            !CanPresentWithinFrequencyCaps(entry, nowMs)) return false;
        const auto interval = std::max(kDefaultInterstitialMinimumIntervalMs, entry.unit.interstitialMinimumIntervalMs);
        return !hasInterstitialPresentation_ ||
               (nowMs >= lastInterstitialPresentationMs_ && nowMs - lastInterstitialPresentationMs_ >= interval);
    }
    void ScheduleRetry(Entry& entry, std::uint64_t nowMs) noexcept {
        if (entry.consecutiveLoadFailures < std::numeric_limits<std::uint32_t>::max())
            ++entry.consecutiveLoadFailures;
        const auto shift = std::min<std::uint32_t>(entry.consecutiveLoadFailures - 1, 20);
        const auto base = std::max<std::uint64_t>(1, entry.unit.retryBaseDelayMs);
        const auto cap = std::max(base, entry.unit.retryMaxDelayMs);
        const auto delay = base > (cap >> shift) ? cap : std::min(cap, base << shift);
        entry.nextRetryAtMs = nowMs > std::numeric_limits<std::uint64_t>::max() - delay
            ? std::numeric_limits<std::uint64_t>::max() : nowMs + delay;
    }
    [[nodiscard]] bool LoadEntry(Entry& entry, std::uint64_t nowMs = 0) noexcept {
        if (nowMs == 0) nowMs = lastInventoryTickMs_;
        nowMs = std::max(nowMs, lastInventoryTickMs_);
        if (!CanRequestAds() || !foreground_ || entry.state == AndroidAdState::Loading ||
            entry.state == AndroidAdState::Loaded || entry.state == AndroidAdState::Showing ||
            entry.loadRequestsThisSession >= entry.unit.maxLoadRequestsPerSession ||
            entry.consecutiveLoadFailures >= entry.unit.maxLoadAttempts ||
            nowMs < entry.nextRetryAtMs ||
            (entry.lastRequestAtMs != 0 && nowMs - entry.lastRequestAtMs < entry.unit.minimumRequestIntervalMs) ||
            nextRequestId_ >= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return false;
        const auto requestId = ++nextRequestId_;
        entry.requestId = requestId; entry.rewardDelivered = false; entry.state = AndroidAdState::Loading;
        ++entry.loadRequestsThisSession;
        entry.lastRequestAtMs = nowMs;
        if (!backend_.Load(entry.unit.key, entry.unit.format, requestId)) {
            entry.state = AndroidAdState::Failed; entry.pendingSafeShow = false;
            ScheduleRetry(entry, nowMs);
            Emit(entry, AndroidAdEventType::LoadFailed, -1, "Android ad backend rejected load.");
            return false;
        }
        return true;
    }
    [[nodiscard]] bool ShowEntry(Entry& entry, std::uint64_t nowMs) noexcept {
        if (!CanRequestAds() || !foreground_ || entry.state != AndroidAdState::Loaded ||
            !CanPresentWithinFrequencyCaps(entry, nowMs)) return false;
        if (!backend_.Show(entry.unit.key, entry.unit.format, entry.requestId)) {
            entry.state = AndroidAdState::Failed;
            Emit(entry, AndroidAdEventType::ShowFailed, -1, "Ad presentation was rejected by the backend.");
            return false;
        }
        entry.state = AndroidAdState::Showing;
        return true;
    }
    [[nodiscard]] bool ShowInterstitialEntry(Entry& entry, std::uint64_t nowMs) noexcept {
        if (entry.unit.format != AndroidAdFormat::Interstitial ||
            !CanPresentInterstitial(entry, nowMs)) return false;
        if (!ShowEntry(entry, nowMs)) return false;
        // Reserve the global cooldown as soon as the SDK accepts presentation.
        lastInterstitialPresentationMs_ = nowMs;
        hasInterstitialPresentation_ = true;
        return true;
    }
    void RefreshHostGate() noexcept {
        if (!backend_.IsReady() && (consentAllowed_ || sdkInitialized_))
            SetConsentAndSdkReady(false, false);
    }

    struct Entry {
        AndroidAdUnit unit;
        AndroidAdState state{AndroidAdState::Idle};
        std::uint64_t requestId{};
        bool rewardDelivered{};
        bool pendingSafeShow{};
        std::uint64_t pendingSafeShowDeadlineMs{};
        std::uint32_t interstitialPresentationsThisSession{};
        std::uint32_t presentationsThisSession{};
        std::uint64_t lastPresentationAtMs{};
        std::uint32_t loadRequestsThisSession{};
        std::uint32_t consecutiveLoadFailures{};
        std::uint64_t nextRetryAtMs{};
        std::uint64_t loadedAtMs{};
        std::uint64_t lastRequestAtMs{};
    };

    [[nodiscard]] Entry* Find(std::string_view key) noexcept {
        const auto it = units_.find(std::string(key));
        return it == units_.end() ? nullptr : &it->second;
    }

    static bool IsPersistent(AndroidAdFormat format) noexcept {
        return format == AndroidAdFormat::Banner ||
               format == AndroidAdFormat::AdaptiveBanner ||
               format == AndroidAdFormat::Native;
    }

    void Emit(const Entry& entry, AndroidAdEventType type, std::int32_t error,
              std::string message) noexcept {
        events_.OnAdEvent(AndroidAdEvent{entry.unit.key, entry.requestId, type,
                                        error, std::move(message), {}, 0});
    }

    IAndroidAdsBackend& backend_;
    IAndroidAdsEvents& events_;
    std::unordered_map<std::string, Entry> units_;
    std::vector<AndroidAdsDiagnostic> diagnostics_;
    AndroidAdsInitializationState sdkInitializationState_{AndroidAdsInitializationState::Unknown};
    std::uint64_t nextRequestId_{};
    std::uint64_t lastObservedTimeMs_{};
    std::uint64_t lastInventoryTickMs_{};
    std::uint64_t lastInterstitialPresentationMs_{};
    bool hasInterstitialPresentation_{};
    bool consentAllowed_{};
    bool sdkInitialized_{};
    bool foreground_{true};
    bool stopped_{};
};


/** Adapter from the Level 6 state machine to the versioned Java-host function table. */
class AndroidAdsHostBackend final : public IAndroidAdsBackend {
public:
    explicit AndroidAdsHostBackend(const GpAndroidAdsApiV1* api) noexcept : api_(api) {}

    void Bind(const GpAndroidAdsApiV1* api) noexcept {
        if (api_ == api) return;
        active_.clear();
        api_ = api;
    }

    [[nodiscard]] bool IsReady() const noexcept override {
        return api_ && api_->abi_version == GPLATFORM_ANDROID_ADS_API_V1 &&
               HasBaseApi() && api_->is_ready &&
               api_->is_ready(api_->user_data) != 0;
    }

    [[nodiscard]] bool Load(std::string_view key, AndroidAdFormat,
                            std::uint64_t requestId) noexcept override {
        if (!api_ || !HasBaseApi() || !api_->load) return false;
        std::string owned(key);
        const bool accepted = api_->load(api_->user_data, owned.c_str(), requestId) != 0;
        if (accepted) active_.insert(std::move(owned));
        return accepted;
    }

    [[nodiscard]] bool Show(std::string_view key, AndroidAdFormat,
                            std::uint64_t requestId) noexcept override {
        if (!HasBaseApi() || !api_->show) return false;
        std::string owned(key);
        return api_->show(api_->user_data, owned.c_str(), requestId) != 0;
    }

    void SetPersistentAdVisible(std::string_view key, bool visible) noexcept override {
        if (!HasBaseApi() || !api_->set_visible) return;
        std::string owned(key);
        (void)api_->set_visible(api_->user_data, owned.c_str(), visible ? 1 : 0);
    }

    void SetForeground(bool foreground) noexcept override {
        if (HasBaseApi() && api_->set_foreground)
            (void)api_->set_foreground(api_->user_data, foreground ? 1 : 0);
    }

    void Destroy(std::string_view key) noexcept override {
        std::string owned(key);
        if (HasBaseApi() && api_->destroy) (void)api_->destroy(api_->user_data, owned.c_str());
        active_.erase(owned);
    }

    void DestroyAll() noexcept override {
        if (HasBaseApi() && api_->destroy) {
            for (const auto& key : active_) (void)api_->destroy(api_->user_data, key.c_str());
        }
        active_.clear();
    }

    [[nodiscard]] bool SetCurrentGameScreen(std::string_view screenId) noexcept override {
        constexpr auto requiredSize = offsetof(GpAndroidAdsApiV1, set_game_screen) +
                                      sizeof(((GpAndroidAdsApiV1*)nullptr)->set_game_screen);
        if (screenId.size() > 128 || !HasBaseApi() || api_->struct_size < requiredSize || !api_->set_game_screen)
            return false;
        std::string owned(screenId);
        return api_->set_game_screen(api_->user_data, owned.c_str()) != 0;
    }

    [[nodiscard]] bool RequestPrivacyOptions() noexcept override {
        constexpr auto requiredSize = offsetof(GpAndroidAdsApiV1, request_privacy_options) +
                                      sizeof(((GpAndroidAdsApiV1*)nullptr)->request_privacy_options);
        return HasBaseApi() && api_->struct_size >= requiredSize && api_->request_privacy_options &&
               api_->request_privacy_options(api_->user_data) != 0;
    }

    [[nodiscard]] bool PrivacyOptionsAvailable() const noexcept override {
        constexpr auto requiredSize = offsetof(GpAndroidAdsApiV1, privacy_options_available) +
                                      sizeof(((GpAndroidAdsApiV1*)nullptr)->privacy_options_available);
        return HasBaseApi() && api_->struct_size >= requiredSize &&
               api_->privacy_options_available &&
               api_->privacy_options_available(api_->user_data) != 0;
    }


private:
    static constexpr std::size_t kBaseApiSize =
        offsetof(GpAndroidAdsApiV1, shutdown) +
        sizeof(((GpAndroidAdsApiV1*)nullptr)->shutdown);

    [[nodiscard]] bool HasBaseApi() const noexcept {
        return api_ && api_->abi_version == GPLATFORM_ANDROID_ADS_API_V1 &&
               api_->struct_size >= kBaseApiSize;
    }

    const GpAndroidAdsApiV1* api_{};
    std::unordered_set<std::string> active_;
};

} // namespace GPlatform::Runtime::Android
