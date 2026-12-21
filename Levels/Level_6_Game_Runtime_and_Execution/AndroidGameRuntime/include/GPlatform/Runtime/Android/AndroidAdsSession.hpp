#pragma once

#include <GPlatform/Runtime/Android/AndroidAdsRuntime.hpp>
#include <GPlatform/Runtime/Android/AndroidGameAds.hpp>
#include <GPlatform/Runtime/Android/AndroidRuntimeShaderManifest.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GPlatform::Runtime::Android {

/**
 * Session-owned Level 6 consumer of the Level 2 Android runtime manifest and
 * the generated Java GMA/UMP host table. Own one instance per game session.
 */
class AndroidAdsSession final {
public:
    AndroidAdsSession(const GpAndroidAdsApiV1* api, IAndroidAdsEvents& events) noexcept
        : backend_(api), runtime_(backend_, events), gameAds_(runtime_), api_(api) {}

    AndroidAdsSession(const AndroidAdsSession&) = delete;
    AndroidAdsSession& operator=(const AndroidAdsSession&) = delete;

    [[nodiscard]] bool ConfigureFromRuntimeManifest(std::string_view manifest,
                                                     std::string& error) noexcept {
        error.clear();
        if (configured_) { error = "Android ads session is already configured."; return false; }
        try {
            shader_manifest_detail::JsonValue root;
            shader_manifest_detail::JsonReader reader(manifest);
            if (!reader.Parse(root)) { error = reader.Error(); return false; }
            const auto* schema = shader_manifest_detail::String(root, "schema");
            if (!schema || *schema != AndroidRuntimeShaderManifest::kSchema) {
                error = "Unsupported Android runtime manifest schema.";
                return false;
            }
            const auto* ads = shader_manifest_detail::Member(root, "ads");
            if (!ads) { configured_ = true; return true; }
            const auto* provider = shader_manifest_detail::String(*ads, "provider");
            const auto* sdkLine = shader_manifest_detail::String(*ads, "sdkLine");
            const auto* unitsValue = shader_manifest_detail::Member(*ads, "adUnits");
            const auto* units = unitsValue
                ? std::get_if<shader_manifest_detail::JsonValue::Array>(&unitsValue->value) : nullptr;
            if (!provider || *provider != "admob" || !sdkLine || *sdkLine != "next-gen" || !units || units->empty()) {
                error = "Runtime manifest ads must contain AdMob Next-Gen adUnits.";
                return false;
            }

            std::vector<AndroidAdUnit> staged;
            staged.reserve(units->size());
            for (const auto& value : *units) {
                const auto* key = shader_manifest_detail::String(value, "id");
                const auto* formatText = shader_manifest_detail::String(value, "format");
                const auto* enabledValue = shader_manifest_detail::Member(value, "enabled");
                const auto* enabled = enabledValue
                    ? std::get_if<bool>(&enabledValue->value) : nullptr;
                if (!key || key->empty() || !formatText || !enabled) {
                    error = "An AdMob ad unit is missing id, format, or enabled.";
                    return false;
                }
                if (!*enabled) continue;
                AndroidAdUnit unit;
                unit.key = *key;
                unit.enabled = true;
                if (*formatText == "banner") unit.format = AndroidAdFormat::Banner;
                else if (*formatText == "adaptive_banner") unit.format = AndroidAdFormat::AdaptiveBanner;
                else if (*formatText == "interstitial") unit.format = AndroidAdFormat::Interstitial;
                else if (*formatText == "rewarded") unit.format = AndroidAdFormat::Rewarded;
                else if (*formatText == "rewarded_interstitial") unit.format = AndroidAdFormat::RewardedInterstitial;
                else if (*formatText == "native") unit.format = AndroidAdFormat::Native;
                else if (*formatText == "app_open") unit.format = AndroidAdFormat::AppOpen;
                else { error = "Unsupported AdMob format: " + *formatText; return false; }

                if (const auto* placement = shader_manifest_detail::String(value, "placement"))
                    unit.placement = *placement;
                if (const auto* trigger = shader_manifest_detail::String(value, "trigger"))
                    unit.trigger = *trigger;
                if (const auto* reward = shader_manifest_detail::Member(value, "reward")) {
                    if (const auto* item = shader_manifest_detail::String(*reward, "item"))
                        unit.rewardItem = *item;
                    const auto amount = shader_manifest_detail::Unsigned(*reward, "amount");
                    if (amount && *amount <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))
                        unit.rewardAmount = static_cast<std::int32_t>(*amount);
                    else { error = "Reward amount is outside the supported range."; return false; }
                }
                if (shader_manifest_detail::Member(value, "maxPresentationsPerSession")) {
                    const auto cap = shader_manifest_detail::Unsigned(value, "maxPresentationsPerSession");
                    if (!cap || *cap > 1000) { error = "Ad presentation cap is invalid or exceeds the export contract."; return false; }
                    unit.maxPresentationsPerSession = static_cast<std::uint32_t>(*cap);
                }
                if (shader_manifest_detail::Member(value, "minimumPresentationIntervalMs")) {
                    const auto interval = shader_manifest_detail::Unsigned(value, "minimumPresentationIntervalMs");
                    if (!interval || *interval > 86400000) { error = "Ad presentation interval is invalid or exceeds the export contract."; return false; }
                    unit.minimumPresentationIntervalMs = *interval;
                }
                if (unit.format == AndroidAdFormat::Interstitial) {
                    unit.maxInterstitialPresentationsPerSession = 8;
                    unit.interstitialMinimumIntervalMs = 120000;
                }
                staged.push_back(std::move(unit));
            }
            if (!staged.empty() && !runtime_.Configure(std::move(staged))) {
                error = "Level 6 rejected the enabled Android ad unit configuration.";
                return false;
            }
            configured_ = true;
            RefreshReadiness();
            return true;
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        } catch (...) {
            error = "Unexpected failure while configuring Android ads.";
            return false;
        }
    }

    /** Reads the exact packaged runtime-manifest asset using the host's Level 2 asset API. */
    [[nodiscard]] bool ConfigureFromHost(const GpAndroidRuntimeHostV1& host,
                                         std::string& error) noexcept {
        if (host.struct_size < offsetof(GpAndroidRuntimeHostV1, ads_api) +
                               sizeof(host.ads_api) ||
            host.abi_version != GPLATFORM_ANDROID_RUNTIME_ABI_V1 ||
            !host.asset_api || !host.runtime_manifest_asset_path ||
            std::string_view(host.runtime_manifest_asset_path) != AndroidRuntimeShaderManifest::kAssetPath ||
            host.asset_api->abi_version != GPLATFORM_ANDROID_ASSET_API_V1 ||
            host.asset_api->struct_size < sizeof(GpAndroidAssetApiV1) ||
            !host.asset_api->open || !host.asset_api->size || !host.asset_api->read ||
            !host.asset_api->close) {
            error = "Android runtime host does not expose the manifest asset provider.";
            return false;
        }
        void* asset = host.asset_api->open(host.asset_store, host.runtime_manifest_asset_path);
        if (!asset) { error = "Unable to open the packaged Android runtime manifest."; return false; }
        const auto size = host.asset_api->size(asset);
        if (size <= 0 || size > 16 * 1024 * 1024) {
            host.asset_api->close(asset);
            error = "Android runtime manifest has an invalid size.";
            return false;
        }
        std::string json(static_cast<std::size_t>(size), '\0');
        const auto read = host.asset_api->read(asset, json.data(), static_cast<std::uint64_t>(size));
        host.asset_api->close(asset);
        if (read != size) { error = "Android runtime manifest read was incomplete."; return false; }
        api_ = host.ads_api;
        backend_.Bind(api_);
        return ConfigureFromRuntimeManifest(json, error);
    }

    void RefreshReadiness() noexcept {
        if (!configured_) return;
        const bool hostReady = backend_.IsReady();
        // The Java isReady contract is the conjunction of current UMP consent and
        // completed GMA initialization. Never open only one half of the gate.
        runtime_.SetConsentAndSdkReady(hostReady, hostReady);
    }

    void PumpHostEvents(std::size_t maximumEvents = 32) noexcept {
        constexpr auto pollApiSize = offsetof(GpAndroidAdsApiV1, poll_event) +
                                     sizeof(((GpAndroidAdsApiV1*)nullptr)->poll_event);
        if (!configured_ || !api_ || api_->abi_version != GPLATFORM_ANDROID_ADS_API_V1 ||
            api_->struct_size < pollApiSize || !api_->poll_event) return;
        RefreshReadiness();
        for (std::size_t i = 0; i < std::min<std::size_t>(maximumEvents, 256); ++i) {
            GpAndroidAdEventV1 event{};
            event.struct_size = sizeof(event);
            const auto result = api_->poll_event(api_->user_data, &event);
            if (result <= 0) break;
            runtime_.OnHostEvent(event);
            RefreshReadiness();
        }
    }

    void OnResume() noexcept { runtime_.OnLifecycleResume(); RefreshReadiness(); }
    void OnPause() noexcept { runtime_.OnLifecyclePause(); }
    void OnStop() noexcept { runtime_.OnLifecycleStop(); }
    void OnDestroy() noexcept { runtime_.OnLifecycleDestroy(); }

    [[nodiscard]] bool SetCurrentGameScreen(std::string_view screen) noexcept {
        return runtime_.SetCurrentGameScreen(screen);
    }
    [[nodiscard]] bool DispatchGameTrigger(std::string_view trigger,
                                           std::uint64_t monotonicNowMs) noexcept {
        RefreshReadiness();
        return runtime_.DispatchGameTrigger(trigger, monotonicNowMs);
    }
    void Tick(std::uint64_t monotonicNowMs, std::size_t maxNewRequests = 2) noexcept {
        RefreshReadiness();
        runtime_.TickInterstitialPolicy(monotonicNowMs, maxNewRequests);
    }

    [[nodiscard]] AndroidGameAds& GameApi() noexcept { return gameAds_; }
    [[nodiscard]] AndroidAdsRuntime& Runtime() noexcept { return runtime_; }
    [[nodiscard]] bool Configured() const noexcept { return configured_; }

private:
    AndroidAdsHostBackend backend_;
    AndroidAdsRuntime runtime_;
    AndroidGameAds gameAds_;
    const GpAndroidAdsApiV1* api_{};
    bool configured_{};
};

} // namespace GPlatform::Runtime::Android
