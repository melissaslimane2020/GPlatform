# Android Ads Runtime Integration (Level 6)

## Ownership

Level 6 owns the runtime-facing ad contract, request state machine, reward delivery, stale-callback rejection, and application lifecycle policy. Level 2 owns the generated Android project, locked GMA/UMP dependencies, generated Java SDK adapter, and export-manifest configuration. The Java adapter is not a second runtime policy engine: it executes SDK operations requested by Level 6 and returns typed events.

## Runtime configuration

The Android runtime manifest carries the validated `ads` object unchanged when AdMob is enabled. Its `adUnits` entries are the source of truth for unit keys, formats, test/production IDs, enablement, trigger, and reward contract. The generated Java bridge receives the same validated configuration and chooses test IDs when `testMode` is true. Disabled units are excluded from Level 6 runtime configuration.

Stable formats in this contract:

- `banner`
- `adaptive_banner`
- `interstitial`
- `rewarded`
- `rewarded_interstitial`
- `native`
- `app_open`

PiP and Squeezeback are not included. They remain Beta and are not accepted by the stable export schema.

## C ABI between GameActivity host and Level 6

`GpAndroidRuntimeHostV1.ads_api` is optional and is null for projects without AdMob. When present, it points to `GpAndroidAdsApiV1`:

- `is_ready`: true only when UMP currently permits ad requests and GMA initialization has completed.
- `load`, `show`, `destroy`: address a configured unit by its stable manifest key and request generation.
- `set_visible`: controls persistent Banner/Native presentation without destroying the loaded ad.
- `set_foreground`: synchronizes Activity foreground state.
- `poll_event`: non-blocking Java event queue drain.
- `shutdown`: releases the generated Java adapter's runtime-owned state.

The host discovers `GPlatformAdMobBridge` using the generated Activity class loader, so arbitrary Android application IDs remain supported. SDK and View operations are marshalled to the Activity main thread. The native host drains up to 32 queued events per pump and forwards them through the optional `GpAndroidRuntimeApiV1.on_ad_event` callback. The callback is optional to preserve the previous Runtime API v1 prefix.

The Level 6 `AndroidAdsRuntime` state machine rejects requests until both consent and SDK initialization gates are open. The game runtime should refresh this gate from `GpAndroidAdsApiV1.is_ready` before issuing load/show operations and forward `on_ad_event` to `AndroidAdsRuntime::OnHostEvent`.

## Lifecycle and format behavior

- Banner and Adaptive Banner use `AdView` and `BannerAdRequest`; Adaptive Banner derives its anchored width from the current display width. The host hides and restores persistent ad views across pause/resume and destroys them on stop/teardown.
- Interstitial loads one-shot inventory, shows only at the game-selected natural transition, expires after one hour, and is destroyed after dismissal or show failure.
- Rewarded uses the SDK reward callback. Level 6 accepts only one reward event per request and verifies the returned reward item and amount against the manifest contract.
- Rewarded Interstitial displays an explicit opt-in reward disclosure before showing, allowing cancellation. The SDK reward callback is authoritative; a dismissal without reward grants nothing.
- Native loads a `NativeAd`, then constructs an Android `NativeAdView` with registered headline/body/advertiser/call-to-action/media assets and visible ad attribution. The SDK-provided AdChoices overlay remains enabled. The NativeAd and NativeAdView are both released on destroy.
- App Open uses an explicit Level 6 trigger decision. Loaded inventory expires after four hours and is never shown after expiry.

Every callback carries the stable unit key and request ID. Level 6 ignores callbacks from older requests, preventing a late SDK response from mutating a replacement ad. Consent revocation tears down loaded/in-flight inventory; the Java adapter independently rechecks UMP and SDK readiness before every load and show.

## Tests

`GPlatformAndroidAdsRuntimeTests` covers all seven stable formats, UMP/GMA gate enforcement, load/show transitions, stale callback rejection, one-time reward delivery, lifecycle visibility and destruction, consent revocation, and the JNI event contract. Android exporter tests verify conditional runtime-manifest propagation, generated bridge configuration, SDK format loaders, and native host wiring.

## Verification boundary

Host-side C++ contract tests can run on a non-Android C++20 toolchain. A generated Android Gradle build, SDK API compilation, UMP consent-device flow, and device lifecycle/ad-format tests still require an Android SDK/NDK environment and real test ad inventory. The generated Java adapter now renders an accessible `Privacy options` button in the game Activity only while the latest UMP consent update reports `PrivacyOptionsRequirementStatus.REQUIRED`. The button is hidden when the requirement is not active or the Activity is backgrounded, invokes `showPrivacyOptionsForm()` on the main thread, refreshes the requirement after dismissal, and immediately destroys loaded/in-flight ad inventory when consent no longer permits requests. The button is owned by the Level 2 generated Android adapter because UMP and the Activity view hierarchy are Android SDK concerns; Level 6 controls its foreground visibility through the existing lifecycle bridge. Do not interpret host contract tests as proof of successful ad serving, consent-policy approval, or device-level accessibility verification.
