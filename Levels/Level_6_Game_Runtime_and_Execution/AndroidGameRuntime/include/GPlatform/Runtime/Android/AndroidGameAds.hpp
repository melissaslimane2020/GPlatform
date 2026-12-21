#pragma once

#include <GPlatform/Runtime/Android/AndroidAdsRuntime.hpp>

#include <string_view>

namespace GPlatform::Runtime::Android {

/**
 * Stable game-facing facade for the Level 6 Android advertising service.
 *
 * Construct one facade around the session-owned AndroidAdsRuntime and expose
 * it to gameplay systems. The runtime's IAndroidAdsEvents implementation is
 * the callback sink: it receives load/show failures, impressions, dismissals,
 * reward grants and local cancellation notifications. Calls must be made on
 * the owning game/runtime thread; the JNI backend marshals Android UI work.
 *
 * Interstitial presentation is intentionally not exposed through Show():
 * game code emits typed/supported transition signals through the runtime's
 * event dispatcher, which enforces configured trigger and frequency policy.
 */
class AndroidGameAds final {
public:
    explicit AndroidGameAds(AndroidAdsRuntime& runtime) noexcept : runtime_(runtime) {}

    AndroidGameAds(const AndroidGameAds&) = delete;
    AndroidGameAds& operator=(const AndroidGameAds&) = delete;

    [[nodiscard]] bool CanRequestAds() const noexcept {
        return runtime_.CanRequestAds();
    }

    [[nodiscard]] bool Load(std::string_view unitKey) noexcept {
        return runtime_.Load(unitKey);
    }

    [[nodiscard]] bool IsReady(std::string_view unitKey) const noexcept {
        return runtime_.CanRequestAds() &&
               runtime_.State(unitKey) == AndroidAdState::Loaded;
    }

    [[nodiscard]] bool Show(std::string_view unitKey) noexcept {
        return runtime_.Show(unitKey);
    }

    [[nodiscard]] bool Cancel(std::string_view unitKey) noexcept {
        return runtime_.Cancel(unitKey);
    }

    /** Use this to conditionally show the Privacy Options row in the game's Settings menu. */
    [[nodiscard]] bool PrivacyOptionsAvailable() const noexcept {
        return runtime_.PrivacyOptionsAvailable();
    }

    [[nodiscard]] bool RequestPrivacyOptions() noexcept {
        return runtime_.ShowPrivacyOptionsForm();
    }

private:
    AndroidAdsRuntime& runtime_;
};

} // namespace GPlatform::Runtime::Android
