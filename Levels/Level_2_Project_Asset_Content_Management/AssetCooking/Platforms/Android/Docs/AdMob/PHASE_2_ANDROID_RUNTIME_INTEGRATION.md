# AdMob Android Runtime Bootstrap (Phase 2)

## Scope

Level 2 Android Exporter conditionally wires Google Mobile Ads Next-Gen and Google User Messaging Platform (UMP) into generated Android projects. The generated bridge performs consent collection and SDK initialization and now includes managed Banner and Adaptive Banner presentation. Other formats remain governed by the Level 6 runtime hand-off and their format-specific generated adapters. Level 10 Studio UI remains out of scope.

## Locked dependencies

The Android toolchain lock pins:
- GMA Next-Gen: `com.google.android.libraries.ads.mobile.sdk:ads-mobile-sdk:1.7.0`
- UMP: `com.google.android.ump:user-messaging-platform:4.0.0`

The dependencies are emitted only when the export manifest contains `ads`. Other platforms and Android projects without AdMob receive no advertising dependencies.

## Generated integration

For an AdMob-enabled export:
1. The generated app module receives both locked dependencies.
2. The generated Android manifest receives `com.google.android.gms.ads.APPLICATION_ID`, required by UMP.
3. The exporter emits `GPlatformAdMobBridge.java` with the same validated App ID.
4. `GPlatformGameActivity.onCreate` starts the bridge after the GameActivity superclass.

At each process launch, the bridge requests a fresh UMP consent-information update, displays any required consent form, and only then checks `canRequestAds()`. A failed update may use the previous decision only when UMP itself still reports that ads may be requested. GMA initialization runs once on a dedicated background executor and receives the same App ID through `InitializationConfig`.

The bridge exposes `canRequestAds()`, `isSdkInitialized()`, `isPrivacyOptionsRequired()`, and `showPrivacyOptionsForm(...)`. The Level 6 `AndroidAdsRuntime::ShowPrivacyOptionsForm()` entry point is available to the game's Settings / Privacy menu through the appended `GpAndroidAdsApiV1.request_privacy_options` callback. The request is marshalled to the Activity main thread; completion/failure is returned through event types 14/15 and `IAndroidAdsEvents::OnPrivacyOptionsResult`. The Java bridge rejects requests when UMP does not currently require privacy options or the Activity is unavailable.

### Privacy entry-point configuration

The optional `ads.privacyOptions` object is validated by the exporter and copied unchanged into the generated runtime manifest and Java bridge configuration:

```json
{
  "privacyOptions": {
    "entryPoint": "both",
    "position": "bottom_start",
    "style": "outlined",
    "marginDp": 12,
    "backgroundColor": "#263238",
    "textColor": "#FFFFFF",
    "labels": {
      "en": "Privacy options",
      "ar": "خيارات الخصوصية",
      "fr": "Options de confidentialité"
    },
    "contentDescriptions": {
      "en": "Open privacy and consent options",
      "ar": "فتح خيارات الخصوصية والموافقة"
    }
  }
}
```

- `entryPoint`: `floating_button` (default), `game_menu` (no overlay button; game menu calls the Level 6 API), or `both`.
- `position`: `top_start`, `top_end`, `bottom_start`, or `bottom_end`; safe-area insets and window relayout are applied.
- `style`: `text`, `filled`, `outlined`, or `icon`.
- `marginDp`: 0-64 dp. Color values are #RRGGBB or #AARRGGBB.
- `labels` and `contentDescriptions`: localized values keyed by BCP-47 language tags. Missing translations fall back to English and then the built-in accessible English label.

The generated Activity notifies the bridge on configuration changes and destruction. The bridge detaches the old window view, avoids stale Activity callbacks removing a newer Activity's control, and recalculates position after root layout changes. The button is keyboard-focusable, clickable, explicitly included in accessibility, has a localized content description, and enforces a 48 dp minimum touch target. Projects using `entryPoint: game_menu` do not receive a floating button and are expected to call the Level 6 API from their own privacy menu.

## Consent testing and audience policy

Every AdMob export now requires an explicit `audience` policy. The project must choose `ageTreatment` (`unspecified`, `child`, or `teen`) and `maxAdContentRating` (`G`, `PG`, `T`, or `MA`). Level 2 applies these values to GMA Next-Gen `RequestConfiguration` before SDK initialization using `AgeRestrictedTreatment` and `MaxAdContentRating`. The UMP consent contract separately exposes `tagForUnderAgeOfConsent`; it is passed to `ConsentRequestParameters.Builder.setTagForUnderAgeOfConsent`. These are deliberate publisher declarations, not automatic age detection. Select them based on the actual target audience and applicable legal obligations; consult qualified legal counsel. Google warns that the publisher certifies its authority and accuracy when setting age treatment.

Example:

```json
{
  "testMode": true,
  "consent": {
    "required": true,
    "provider": "ump",
    "testDeviceHashedIds": ["33BE2250B43518CCDA7DE426D04EE231"],
    "debugGeography": "EEA",
    "resetStateBeforeRequest": true,
    "tagForUnderAgeOfConsent": true
  },
  "audience": {
    "ageTreatment": "child",
    "maxAdContentRating": "G"
  }
}
```

- `testDeviceHashedIds` accepts unique 32-character hexadecimal UMP hashed device IDs. UMP logs the ID after `requestConsentInfoUpdate`; emulators are already treated as test devices by UMP and do not need manual registration.
- `debugGeography` accepts `disabled`, `EEA`, or `NOT_EEA`. UMP applies forced geography only on test devices. The bridge maps the values to `ConsentDebugSettings.DebugGeography` and passes the settings into `ConsentRequestParameters`.
- `resetStateBeforeRequest` invokes UMP `ConsentInformation.reset()` immediately before the next update, allowing a clean first-run/UNKNOWN-state test. This is a test-only switch and is rejected for release exports.
- Test device IDs, forced geography, and consent reset require `testMode: true` and are rejected for release builds. Release exports must set `testMode: false`; the generated release bridge compiles the debug-settings gate to `false`.
- `tagForUnderAgeOfConsent` is an explicit UMP request parameter. It is independent of the GMA age-treatment setting and must be chosen intentionally.
- UMP statuses are logged distinctly as `UNKNOWN`, `REQUIRED`, `NOT_REQUIRED`, and `OBTAINED`. Ads remain gated by UMP's authoritative `canRequestAds()`, not by a locally inferred status mapping. `UNKNOWN` is expected before the first completed update; `REQUIRED` means consent is pending; `NOT_REQUIRED` means no consent message applies; `OBTAINED` means consent was collected.

The generated Android instrumentation suite verifies the status-name mapping for UNKNOWN, REQUIRED, NOT_REQUIRED, and OBTAINED. Exporter tests verify test-device validation, EEA debug settings, reset behavior, audience policy generation, and rejection of debug/test settings in release builds. A forced EEA result still depends on a valid AdMob app, an approved account, and a published UMP message targeted to the app; debug geography cannot manufacture an unpublished or ineligible message.

## Non-AdMob exports

When `ads` is absent, generated projects contain no AdMob/UMP Gradle dependencies, no AdMob App ID metadata, no AdMob bridge class, and no Activity bootstrap call.

## Verification boundary

Exporter tests cover conditional dependencies, Manifest metadata, bridge generation, UMP-before-GMA ordering, privacy configuration validation, and generation of Android instrumentation tests for accessibility, resize, and Activity recreation. A device build and consent-flow test still need to be run on an Android SDK-equipped machine. Until that verification is complete, this bootstrap is not a claim that ad-format support is ready.

## Phase 3 runtime hand-off

The generated runtime manifest now carries the validated `ads` configuration when enabled. Level 6 consumes unit keys and reward contracts through its versioned Android ads API; the GameActivity host bridges that API to the generated Java GMA adapter and forwards asynchronous events back to the runtime. Format-specific loading and presentation lifecycle are documented in `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Docs/ANDROID_ADS_RUNTIME.md`.

The native host contract and Level 6 state machine are implemented with host-side tests. Android Gradle compilation and real-device consent/ad lifecycle verification remain required before treating the integration as production-ready.


## Banner presentation policy and safe layout

Banner units may include an optional per-unit `banner` policy:

```json
{
  "id": "banner-main",
  "format": "adaptive_banner",
  "enabled": true,
  "placement": "bottom",
  "banner": {
    "visibleOnScreens": ["MainMenu", "Gameplay"],
    "size": "adaptive",
    "position": "bottom",
    "reserveContentSpace": true
  }
}
```

- `visibleOnScreens` is an allow-list of stable game screen/scene IDs. An empty or omitted list means all screens. The game reports transitions through the Level 6 API, `AndroidAdsRuntime::SetCurrentGameScreen(screenId)`. Level 6 forwards the notification through the optional `GpAndroidAdsApiV1.set_game_screen` tail callback and the JNI bridge to `GPlatformAdMobBridge.setCurrentGameScreen(screenId)`. The bridge selects the first enabled matching banner, hides non-matching banners, and loads the selected banner only after consent and SDK initialization gates open. The optional tail is size-gated so older v1 host tables remain valid.
- `size` selects `standard` or `adaptive`. Adaptive sizing uses the actual Activity content width, not the physical display width, and is recalculated after root layout and Activity configuration changes. A settled width change is debounced for 180 ms to avoid requests for intermediate layout sizes; the old AdView and its in-flight/loaded ad are destroyed, then a fresh BannerAdRequest is created with the new anchored adaptive size. Stale callbacks are rejected by the request-generation check, and a return to the currently requested width does not issue another request. Standard fixed-size banners do not use this adaptive reload path.
- `position` selects `top` or `bottom`; legacy `placement` remains the fallback.
- `reserveContentSpace` defaults to true. After the banner is measured, the bridge reserves its height in the Activity content root and offsets the ad into the reserved edge slot. The original root padding is restored when the banner is hidden, replaced, destroyed, or the Activity is destroyed.

Example native game integration: call `adsRuntime.SetCurrentGameScreen("MainMenu")` when the main menu becomes active and `adsRuntime.SetCurrentGameScreen("Gameplay")` on gameplay entry. The ID must match the export allow-list exactly. The manager displays a banner only when its screen policy matches, the runtime is resumed, UMP permits requests, and GMA initialization completed. Re-entering a screen reuses an already loaded banner rather than issuing a duplicate request. Activity recreation detaches and destroys Activity-bound banner views; the next Activity gets a fresh view and recalculated size.

### Refresh and retry policy

Refresh cadence is controlled by the AdMob ad-unit settings. The Next-Gen SDK performs configured automatic refresh while the banner is visible. The bridge does not run a competing timer, does not issue a second request after a refresh failure, and does not retry failed banner requests in a tight loop. If automatic refresh is not configured, subsequent requests remain under the game's normal runtime lifecycle. See Google's [Next-Gen banner refresh guidance](https://developers.google.com/admob/android/next-gen/banner) and [AdView lifecycle API](https://developers.google.com/admob/android/next-gen/reference/com/google/android/libraries/ads/mobile/sdk/banner/AdView).

Exporter validation rejects malformed screen allow-lists, unsupported sizes/positions, non-boolean reservation settings, and banner policy on non-banner formats. Generated bridge tests assert screen selection, adaptive resize hooks, and reservation restoration. Device verification is still required for actual GameActivity surface insets and orientation behavior across Android versions.\n\n## App Open lifecycle manager

App Open units are lifecycle policies, not ordinary full-screen placements. The validated `trigger` is one of:

- `cold-start`: one opportunity for the initial foreground session after the game reports a content screen.
- `foreground-resume`: an opportunity after the Activity/runtime returns from background.
- `both`: both opportunities, each at most once per qualifying transition.

The generated bridge owns the opportunity manager. It does not display App Open directly from `onResume` or immediately when a load completes:

1. Level 6 foreground notifications are forwarded through the existing ads API to `setRuntimeResumed`. The game's screen transition notifications reach `setCurrentGameScreen`.
2. The manager waits until UMP permits requests, GMA initialization has completed, the runtime is foregrounded, and a non-empty game screen is active. Screen IDs containing `loading`, `splash`, `boot`, `consent`, or `privacy` are treated as non-content screens.
3. A 1200 ms stability window is applied. A screen transition cancels the pending opportunity and starts a new window for the new screen. The callback captures the screen and generation so an older delayed load cannot display over a newer transition.
4. The app-open opportunity is deferred while UMP privacy UI is showing. It is also rejected if the Activity is finishing, consent/SDK readiness is lost, the app is backgrounded, or the loaded ad exceeds the four-hour TTL.
5. If a valid ad is already cached it is shown; otherwise the manager loads one and shows it only if the same foreground/content opportunity remains valid. Load/show failures are surfaced as normal AdMob events and the ad is destroyed through the shared inventory cleanup path.

Example:

```json
{
  "id": "app-open-main",
  "format": "app_open",
  "enabled": true,
  "trigger": "both",
  "testUnitId": "ca-app-pub-3940256099942544/9257395921",
  "productionUnitId": "ca-app-pub-1234567890123456/1234567896"
}
```

The game should report stable, user-visible screen IDs through the existing Level 6 screen API, for example `Loading` while assets are being prepared and `MainMenu` after the first playable/content screen is ready. The manager intentionally does not infer readiness from Activity resume alone. If a project uses other loading/consent screen names, those names should also be kept out of its app-open trigger window by reporting the actual content screen only after readiness.

Exporter validation and the JSON schema reject unsupported App Open trigger values. Regression tests cover the lifecycle manager's cold-start/resume policies, delayed stability gate, cancellation on screen transitions, UMP privacy gate, loading-screen suppression, expiry handling, and trigger validation. Android device testing is still required to verify the exact transition timing and SDK behavior across cold launch, rapid scene changes, background/foreground return, and UMP form display.

## Native ad presentation policy

Native ad units may declare an optional `native` object. Level 2 validates the object before generation and the generated bridge applies it when constructing the SDK-registered `NativeAdView`:

```json
{
  "id": "native-main",
  "format": "native",
  "enabled": true,
  "placement": "bottom",
  "native": {
    "position": "bottom",
    "visibleOnScreens": ["MainMenu", "Results"],
    "marginDp": 12,
    "paddingDp": 12,
    "mediaHeightDp": 180,
    "showBody": true,
    "showAdvertiser": true,
    "showCallToAction": true,
    "showMedia": true,
    "backgroundColor": "#FFFFFFFF",
    "textColor": "#FF202124",
    "accentColor": "#FF1565C0",
    "headlineSizeSp": 18,
    "bodySizeSp": 14
  }
}
```

- `position`: `top`, `bottom`, or `center`; legacy `placement` is the fallback.
- `visibleOnScreens`: optional allow-list of game screen IDs. When present, the native presentation is rejected unless the current screen matches. The game reports screen changes through the existing Level 6 screen API.
- `marginDp`, `paddingDp`, and `mediaHeightDp` are converted using the Activity display density. Text sizes are in sp. Values are range-checked by the exporter.
- Optional body, advertiser, CTA, and media assets are only attached when enabled and supplied by the SDK. Empty text assets are omitted rather than rendered as blank rows. Headline remains optional and is omitted when absent.
- Colors accept `#RRGGBB` or `#AARRGGBB`. The attribution label remains visible and the SDK-owned AdChoices overlay is not replaced or covered by a custom control.
- The NativeAdView is registered with the NativeAd before attachment. Impression/click callbacks are accepted only while the same request and view remain current. Destruction detaches the view, destroys NativeAdView, then destroys NativeAd through the shared inventory cleanup path.

Exporter regression tests cover style generation, dp conversion, optional-asset handling hooks, request/view callback identity, destruction, and invalid style rejection. Device-level verification of actual SDK asset combinations, AdChoices placement, touch interaction, and Activity recreation remains necessary before production release.

## Rewarded Interstitial opt-in and reward callback

The generated Rewarded Interstitial flow presents the reward description and explicit Continue/Cancel choices before invoking the SDK. Cancel or dismissing the opt-in dialog destroys the loaded ad without emitting `RewardEarned`. Continuing attaches the full-screen event callback and passes the same captured Level 6 request ID into the SDK reward callback. The reward bridge rejects callbacks whose request generation is no longer current and emits at most one reward event for that request. This request identity is required by the shared `emitReward(unit, state, requestId, reward)` contract; omitting it is a Java compile-time error and would also remove the stale-request guard.\n

## Level 6 frequency-cap configuration hand-off

The Android export schema accepts two optional fields on each `ads.adUnits[]` entry:

- `maxPresentationsPerSession`: integer from 0 to 1000. Zero or omission means no additional per-unit cap.
- `minimumPresentationIntervalMs`: integer from 0 to 86,400,000. Zero or omission disables per-unit spacing.

These values are part of the validated `ads` configuration copied into the generated runtime manifest. Level 6 maps them to the matching `AndroidAdUnit` fields and enforces them before direct presentation. The cap is consumed only on the matching SDK `Shown` event, not on load, show dispatch, or failure. Interstitials retain their additional safe-trigger and global cooldown rules.

This is a per-runtime-session policy, not an account-wide or cross-process cap. Durable caps require a game-owned store and a stable player/account key. The exporter must not silently claim persistence or create an unreliable local identity.
## Java bridge signature and callback-generation contract

The generated Java bridge uses the pinned GMA Next-Gen 1.7.0 callback surface:
- `InterstitialAd.load`, `RewardedAd.load`, `RewardedInterstitialAd.load`, and `AppOpenAd.load` each pair their ad type with `AdLoadCallback<ThatAdType>`.
- Banner loading pairs `AdView.loadAd` with `AdLoadCallback<BannerAd>`; native loading uses `NativeAdLoaderCallback`.
- Interstitial and App Open presentation use `show(Activity)`. Rewarded and Rewarded Interstitial use `show(Activity, OnUserEarnedRewardListener)`.
- The shared reward adapter contract is `emitReward(unit, state, requestId, reward)`. Both rewarded formats pass the same captured request generation used by their load and full-screen callbacks. Reward delivery remains one-shot per request.

Every SDK callback that can publish an event is tied to the captured request generation. Load callbacks destroy late-loaded ad objects instead of installing them into a newer request. Full-screen shown, impression, click, dismissal, and show-failure callbacks reject an obsolete request. Banner and native callbacks additionally verify that the Activity-owned view is still the current view. `destroyState` invalidates the request before detaching/destroying SDK objects, so callbacks racing with teardown cannot publish events for a released object. Queued presentation also verifies that its Activity is still the currently bound, non-finishing Activity.

The SDK-independent static regression suite is `Tests/test_android_admob_bridge_contract.py`. It locks the reward callback arity and both call sites, format-specific Next-Gen load callback types, guarded event callbacks, teardown invalidation order, and Activity-generation check. Run it with:

```sh
python -m unittest Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests/test_android_admob_bridge_contract.py
```

The opt-in Gradle integration test remains the authoritative compiler check against the pinned SDK artifacts. Static checks do not replace that Android SDK/Gradle compilation or device lifecycle verification.