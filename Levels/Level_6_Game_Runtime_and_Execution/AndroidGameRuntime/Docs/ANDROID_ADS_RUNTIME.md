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
- Optional tail `set_game_screen`: forwards a stable game scene/screen ID to Level 2's banner presentation manager. The callback is guarded by `struct_size`; older API v1 host tables remain valid.
- `shutdown`: releases the generated Java adapter's runtime-owned state.

The host discovers `GPlatformAdMobBridge` using the generated Activity class loader, so arbitrary Android application IDs remain supported. SDK and View operations are marshalled to the Activity main thread. The native host drains up to 32 queued events per pump and forwards them through the optional `GpAndroidRuntimeApiV1.on_ad_event` callback. The callback is optional to preserve the previous Runtime API v1 prefix.

### SDK initialization diagnostics and recovery

The generated Java adapter publishes initialization and consent diagnostics through the existing GpAndroidAdEventV1 queue, so the JNI poller and host event pump deliver them to Level 6 without a second transport. SDK lifecycle events use the reserved unit key __gplatform_sdk__; component diagnostics use the component identifier in unit_key (the ABI field carries up to 96 bytes). Every diagnostic has a non-zero attempt number in request_id, latency in reward_amount, the SDK/UMP error code in error_code, and detail in message. Component names are normalized as `UMP/ConsentInfoUpdate`, `UMP/ConsentForm`, `UMP/PrivacyOptions`, `GMA`, `Exporter/Configuration`, or the mediation adapter identifier. Level 6 maps these to the Consent, SDK, Runtime, and Adapter error domains and to ConsentUpdate, ConsentForm, PrivacyOptions, SdkInitialization, Runtime, or AdapterInitialization operations. Event types 9-13 remain the shared diagnostic transport; they are not ad-unit requests.

Level 2 reports:
- UMP consent update/form failures as UMP component failures.
- Each GMA Next-Gen mediation adapter's initialization state, latency, and SDK-provided description from InitializationStatus.getAdapterStatusMap().
- Total SDK initialization latency from InitializationStatus.getTotalLatency().
- Initialization exceptions, callback timeouts, attempt number, retry schedule, and terminal exhaustion.

GMA core readiness is deliberately distinct from adapter health. A completed SDK initialization opens the core readiness gate even if an individual adapter reports FAILED or TIMED_OUT; those adapter failures remain visible as component diagnostics and do not incorrectly disable healthy adapters. Unit load and presentation failures are also retained as per-unit component diagnostics in Level 6; stale or duplicate request callbacks are rejected before entering the diagnostic history.

Initialization retries are bounded to four attempts. Every failed attempt emits an explicit FAILED diagnostic before any RETRY_SCHEDULED diagnostic. A callback timeout is 30 seconds; transient runtime exceptions/timeouts schedule exponential delays of 1, 2, and 4 seconds. Exhaustion emits a terminal failure event and leaves ad requests gated. Consent is rechecked before each attempt, and no retry runs after the consent gate closes.

Level 6 converts these events into AndroidAdsDiagnostic records, notifies IAndroidAdsEvents::OnAdsDiagnostic, and retains the most recent 128 records for inspection through InitializationDiagnostics(). The current core state is exposed independently through SdkInitializationState(), so adapter-status events cannot overwrite the SDK's READY/FAILED state. Retry events expose retryAfterMs; adapter and unit failures retain their component, error code, latency, and message. Existing ad events continue through OnAdEvent unchanged.

The Level 6 `AndroidAdsRuntime` state machine rejects requests until both consent and SDK initialization gates are open. The game runtime should refresh this gate from `GpAndroidAdsApiV1.is_ready` before issuing load/show operations and forward `on_ad_event` to `AndroidAdsRuntime::OnHostEvent`.

## Lifecycle and format behavior

- Banner and Adaptive Banner use `AdView` and `BannerAdRequest`; Adaptive Banner derives its anchored width from the actual Activity content area and recalculates after layout/orientation changes. The host hides and restores persistent ad views across pause/resume and destroys them on stop/teardown.
- Interstitial loads one-shot inventory, shows only at the game-selected natural transition, expires after one hour, and is destroyed after dismissal or show failure.
- Rewarded uses the SDK reward callback. Level 6 accepts only one reward event per request and verifies the returned reward item and amount against the manifest contract.
- Rewarded Interstitial displays an explicit opt-in reward disclosure before showing, allowing cancellation. The SDK reward callback is authoritative; a dismissal without reward grants nothing.
- Native loads a `NativeAd`, then constructs an Android `NativeAdView` with registered headline/body/advertiser/call-to-action/media assets and visible ad attribution. The SDK-provided AdChoices overlay remains enabled. The NativeAd and NativeAdView are both released on destroy.
- App Open uses an explicit Level 6 trigger decision. Loaded inventory expires after four hours and is never shown after expiry.

Every callback carries the stable unit key and request ID. Level 6 ignores callbacks from older requests, preventing a late SDK response from mutating a replacement ad. Consent revocation tears down loaded/in-flight inventory; the Java adapter independently rechecks UMP and SDK readiness before every load and show.

## Per-unit frequency capping

Level 6 supports an optional per-unit presentation cap and minimum interval for all directly presented formats, including Rewarded and Rewarded Interstitial. The fields are part of the Level 6 `AndroidAdUnit` contract:

- `maxPresentationsPerSession`: maximum accepted SDK `Shown` callbacks for that unit in the current runtime session. Zero means unlimited.
- `minimumPresentationIntervalMs`: minimum monotonic interval between confirmed presentations of that unit. Zero disables interval spacing.

Both checks run before a direct `Show` request. Interstitials apply these additional constraints on top of their existing safe-trigger, per-unit interstitial session cap, and cross-unit cooldown. A presentation is counted only after the matching request receives the SDK `Shown` event; load attempts, failed shows, stale callbacks, and a merely accepted Java dispatch do not consume the cap. A dismissal may replenish inventory, but it cannot bypass the presentation policy.

These counters are in-memory and reset with the Level 6 runtime session. They are not a durable cross-process/game-account frequency cap. A cross-session cap requires a game-owned persistence implementation and a trusted account identity; do not simulate that guarantee with local ad SDK state or claim it is enforced by this contract.

## Tests

`GPlatformAndroidAdsRuntimeTests` covers all seven stable formats, UMP/GMA gate enforcement, load/show transitions, stale callback rejection, one-time reward delivery, lifecycle visibility and destruction, consent revocation, and the JNI event contract. It also injects initialization-start, retry-scheduled, adapter-failure, and initialization-success events to prove that a failed attempt can recover and that adapter/unit failures remain independently diagnosable. Android exporter tests verify conditional runtime-manifest propagation, generated bridge configuration, SDK format loaders, initialization retry bounds/timeouts, adapter status extraction, and native host wiring.

## Verification boundary

Host-side C++ contract tests can run on a non-Android C++20 toolchain. A generated Android Gradle build, SDK API compilation, UMP consent-device flow, and device lifecycle/ad-format tests still require an Android SDK/NDK environment and real test ad inventory. The generated Java adapter now renders an accessible `Privacy options` button in the game Activity only while the latest UMP consent update reports `PrivacyOptionsRequirementStatus.REQUIRED`. The button is hidden when the requirement is not active or the Activity is backgrounded, invokes `showPrivacyOptionsForm()` on the main thread, refreshes the requirement after dismissal, and immediately destroys loaded/in-flight ad inventory when consent no longer permits requests. The button is owned by the Level 2 generated Android adapter because UMP and the Activity view hierarchy are Android SDK concerns; Level 6 controls its foreground visibility through the existing lifecycle bridge. Do not interpret host contract tests as proof of successful ad serving, consent-policy approval, or device-level accessibility verification.


## Game Settings and Privacy Options

The game can place its own Privacy entry inside its Settings / Privacy menu instead of relying on a generated overlay control. Level 6 exposes `AndroidGameAds::PrivacyOptionsAvailable()` to conditionally show the row only while the latest UMP state reports `PrivacyOptionsRequirementStatus.REQUIRED`, and `RequestPrivacyOptions()` to present the publisher form. Availability travels through the optional tail callback `GpAndroidAdsApiV1.privacy_options_available`; presentation travels through `request_privacy_options`. Both are exposed by the Level 2 generated Java bridge and JNI adapter. Older v1 hosts remain compatible because both callbacks are optional tail extensions. The game should re-check availability when opening its Settings screen and after the privacy result callback, rather than permanently caching the row's visibility.

The result returns through the existing `GpAndroidAdEventV1` queue:
- `GP_ANDROID_ADS_PRIVACY_OPTIONS_COMPLETED` (14): the UMP form was dismissed without an SDK error.
- `GP_ANDROID_ADS_PRIVACY_OPTIONS_FAILED` (15): presentation failed or the Activity/requirement became unavailable after dispatch.
- Both use `unit_key="__gplatform_privacy__"`; failure detail is in `message`. Level 6 forwards the result through `IAndroidAdsEvents::OnPrivacyOptionsResult(bool, message)`.

The Java floating entry point is independently configurable by the Level 2 `ads.privacyOptions` export contract. `entryPoint` supports `floating_button`, `game_menu`, and `both`; menu-only projects call the Level 6 method. Position, visual style, dp margin, colors, localized labels, and localized accessibility descriptions are exporter-validated. The generated Activity explicitly releases the control on destruction and refreshes it on configuration changes; a root-layout listener recalculates safe-area placement after window resize. UMP form presentation is serialized, and a generation token prevents a late callback from an old Activity from completing or clearing a newer form request. The button exposes a localized accessible name, focus/click semantics, and a minimum 48 dp target.

Android exporter generation also emits an instrumentation test Activity and `PrivacyOptionsAccessibilityTest`. The test exercises the real Android Button accessibility node and activation, touch-target size, resize handling, old-window detachment, and reattachment after Activity recreation. These are device/emulator instrumentation tests, not host-side C++ simulations; run the generated project's `connectedDebugAndroidTest` task on an Android test device to execute them. No workflow is run by repository automation as part of this change.


## App Open lifecycle ownership

Level 2's generated Android GMA adapter owns the App Open presentation manager because it owns the SDK object, UMP state, Activity reference, and full-screen callbacks. Level 6 supplies the two lifecycle signals already present in the versioned ads API: `set_foreground` and the optional `set_game_screen` callback. The manager only schedules an App Open opportunity after consent and SDK readiness, a foreground runtime, and a stable content screen are all confirmed. It suppresses opportunities during UMP consent/privacy presentation and known loading/splash/boot screens, debounces screen changes, and binds delayed work to a screen generation.

The App Open export trigger is a policy value: `cold-start`, `foreground-resume`, or `both`. It is not a request to show immediately on Activity resume. The game should publish `Loading` while content is being prepared and the actual stable scene ID (for example `MainMenu`) only after content is ready. A return from background is distinguished from the initial resume; UMP consent-form pauses are not counted as user background transitions. See the Level 2 Phase 2 integration document for the complete policy and exporter schema.

## Banner screen policy

UMP debug geography is configured under `ads.consent.debugGeography` and is active only for non-release test exports: `disabled`, `EEA`, `OTHER`, `REGULATED_US_STATE`, or `REGULATED_OTHER`. `NOT_EEA` remains a compatibility alias for `OTHER`; new projects should use `OTHER`. UMP applies forced geography only to registered test devices (emulators are automatically recognized by current UMP versions). The separate `testDeviceHashedIds` list is also used for test ad requests. `resetStateBeforeRequest` invokes UMP's test-only consent reset and is rejected for release exports. Test mode selects Google's test ad unit IDs and must never be enabled for release.

The Level 2 export contract accepts a per-banner `banner.visibleOnScreens` allow-list, `size` (`standard` or `adaptive`), `position` (`top` or `bottom`), and `reserveContentSpace`. Level 6 forwards screen transitions through:

```cpp
adsRuntime.SetCurrentGameScreen("MainMenu");
adsRuntime.SetCurrentGameScreen("Gameplay");
```

The IDs must match the export allow-list exactly. An omitted/empty allow-list preserves the legacy all-screen behavior. The C ABI extension is an optional tail field, so consumers that provide the earlier v1 struct size continue to work and simply do not receive automatic screen notifications.

Level 2 chooses the first enabled banner matching the active screen, automatically loads it once consent and SDK gates are open, hides other banner units, and reuses a loaded view when the game returns to a matching screen. The manager reserves the measured banner height in the Activity content root when `reserveContentSpace` is enabled, restoring the previous root padding when hidden or destroyed. Adaptive width is recalculated from the actual content root and Android window insets after orientation/configuration changes.

The generated instrumentation policy test verifies empty allow-list behavior and exact screen matching. Level 6 host tests verify the optional screen callback and backwards compatibility with older v1 API struct sizes. Refresh cadence remains configured in AdMob; the Java bridge does not compete with SDK refresh using its own timer or retry failed refreshes.

Screen IDs in `visibleOnScreens` are stable ASCII identifiers (letters, digits, spaces, `_`, `.`, `:`, `/`, and `-`) so they can cross the JNI boundary without lossy encoding. Matching is exact and case-sensitive.

## Interstitial trigger dispatch and presentation policy

Level 6 owns the trigger dispatcher. A configured `adUnits[].trigger` is matched against a real game transition through `AndroidAdsRuntime::DispatchGameTrigger(trigger, monotonicTimeMs)`; storing the string in the manifest alone never causes a presentation. The game/runtime integration must call this method when the corresponding transition is committed, for example:

```cpp
adsRuntime.DispatchGameTrigger("level-complete", monotonicTimeMs);
```

Only `level-complete`, `checkpoint-reached`, `chapter-complete`, and `return-to-menu` are accepted as safe transitions. If matching inventory is not loaded, Level 6 starts a load and permits automatic presentation only if the ad becomes ready within a 10-second transition grace window. The game loop calls `TickInterstitialPolicy(monotonicTimeMs)` to expire pending opportunities; late inventory remains preloaded and is not shown at an unrelated time.

The runtime enforces a session cap of eight presentations per unit and a global minimum interval of 120 seconds between interstitials. A direct `Show(unitKey)` call is rejected for Interstitial format, preventing callers from bypassing the safe-transition dispatcher. The cap increments on the SDK `Shown` event. After dismissal, the consumed SDK object is destroyed and a replacement is preloaded when consent, SDK readiness, foreground state, and the session cap permit. Load failures do not cause immediate retry loops; another matching game transition may initiate a new load. Show failures release the failed object and wait for the next safe trigger.

The actual game/runtime transition must be delivered to `DispatchGameTrigger`; this is the missing execution link between export configuration and presentation. This policy remains in Level 6, while Level 2 remains the SDK adapter and executes the resulting load/show requests.
## Level 6 session consumer and host wiring

`AndroidAdsSession.hpp` is the session-owned consumer that closes the previous manifest-to-runtime gap. It reads the packaged `gplatform-runtime-manifest.json` through `GpAndroidRuntimeHostV1.asset_api` and `runtime_manifest_asset_path`, validates the runtime-manifest schema identity and the AdMob Next-Gen contract, and converts each enabled `ads.adUnits[]` entry into one `AndroidAdUnit`. Disabled entries are deliberately not registered. It maps all seven stable format strings, reward item/amount, trigger, placement, and the per-unit presentation cap/interval. Invalid types or out-of-contract values fail configuration rather than silently falling back.

The session constructs and owns `AndroidAdsHostBackend`, `AndroidAdsRuntime`, and the `AndroidGameAds` facade. The host backend binds to `GpAndroidRuntimeHostV1.ads_api`; it forwards load/show/destroy/visibility/privacy/screen operations to the generated JNI bridge. `PumpHostEvents()` drains the Java event queue and forwards each typed event to `AndroidAdsRuntime::OnHostEvent`, so load/show/reward/UMP/GMA diagnostics pass through the existing request state machine and stale request IDs remain rejected there.

The Java `is_ready` callback is the authoritative combined gate: it is true only while current UMP consent permits requests and GMA initialization has completed. Level 6 refreshes that value before operations and during event pumping, opening both runtime gate inputs together and closing both when the combined host gate closes. SDK initialization and adapter diagnostics continue through the typed event queue. This avoids treating GMA initialization alone as consent approval.

`AndroidHostCoordinator` accepts an optional `AndroidAdsSession*`. When supplied, it forwards resume/pause/stop/destroy, pumps Java events from the existing GameActivity frame callback, and ticks the inventory/interstitial policy using a monotonic session clock and one bounded request budget per frame. No additional thread or second frame loop is created. The game-facing API is reachable from `AndroidHostCoordinator::Ads()->GameApi()`; use `Load`, `IsReady`, `Show`, `Cancel`, and `RequestPrivacyOptions` for direct game actions, and `DispatchGameTrigger` for configured interstitial transitions.

Typical host construction order:

```cpp
AndroidAdsSession adsSession(jniAdsBridge.Api(), gameAdsEvents);
std::string adsConfigurationError;
if (!adsSession.ConfigureFromHost(runtimeHost, adsConfigurationError)) {
    // Treat invalid/missing manifest or host asset API as an export/runtime configuration error.
}
AndroidHostCoordinator coordinator(gameSession, renderer, audio, &adsSession);
```

`GPlatformAndroidAdsSessionTests` covers runtime-manifest parsing, enabled/disabled unit registration, reward mapping and event delivery, interstitial trigger dispatch, malformed-manifest rejection, no-ads exports, and loading the manifest through the versioned host asset API. Host tests do not replace an Android device test of the generated Java/JNI bridge.

## Phase C: complete ad lifecycle and trigger routing

- `DispatchGameTrigger` now routes recognized safe transitions across configured formats: Banner/Adaptive Banner and Native placements are loaded into their persistent host views; Interstitial uses the global cooldown and per-unit caps; App Open is presented only inside the transition grace window.
- Rewarded and Rewarded Interstitial inventory is never auto-presented by a gameplay trigger. They remain explicitly requested by gameplay through the game-facing API.
- App Open load completion is tied to the pending trigger and its deadline. A late load is retained as inventory but is not unexpectedly shown after the transition has passed.
- Dismissal replenishes eligible non-persistent inventory. Presentation failures invalidate and destroy the failed host object, enter exponential retry backoff, and are replenished by the bounded inventory tick. Persistent view failures are no longer treated as successful loaded views.
- Loaded inventory TTL applies to all formats. Retry and request budgets remain bounded per unit and per inventory tick.
- The host coordinator pumps ads events and inventory policy independently of whether the gameplay session accepts its current frame advance. This prevents a temporary gameplay-frame stall from freezing SDK callbacks, expiry, or retry processing.
- Pause hides persistent views and closes the host foreground gate; resume restores the gate and eligible views; stop destroys host ad objects and allows inventory to be rebuilt on resume; destroy permanently closes the session.
- These contracts are covered by runtime tests for Banner/Native/App Open trigger routing and show-failure recovery. Device/JNI behavior still requires Android instrumentation on a configured toolchain.


## Phase D: game reward authority and persistence

`include/GPlatform/Runtime/Android/AndroidRewardService.hpp` defines the Level 6 reward contract and the authoritative client-side grant pipeline.

### Reward contract

Each reward contract binds exactly one rewarded ad unit to a stable game reward identifier, item key, positive amount, and verification mode. Duplicate reward IDs, duplicate ad-unit bindings, malformed identifiers, and non-positive amounts are rejected during configuration. The service accepts only the exact item and amount already validated by `AndroidAdsRuntime`; it does not trust arbitrary values from game code.

### Grant and de-duplication

Construct `AndroidRewardService` as the `IAndroidAdsEvents` implementation passed to `AndroidAdsSession`. It validates `RewardEarned`, commits the grant through `IAndroidRewardStore`, and only then notifies `IAndroidRewardEvents::OnRewardGranted`. Other ad events and diagnostics are forwarded to the downstream event sink.

The save-system adapter must implement `IAndroidRewardStore::Commit` as one atomic durable operation: persist the reward mutation and its idempotency key together. A duplicate key returns `AlreadyCommitted` and must not mutate the player's balance again. A storage error is reported as rejection and is never acknowledged as a grant. Client-callback idempotency is scoped by session ID, ad unit, and request generation. This prevents callback replay and duplicate processing within a saved session; account-wide deduplication requires the server transaction identity.

### Save-game integration

The reward service deliberately does not invent a second save-file format or write directly beside the game's save system. The owner of the game's save data implements `IAndroidRewardStore` using its existing transactional save mechanism. The atomic record must contain the reward ID, item, amount, session/request identity, and idempotency key. The game save transaction must commit the inventory/currency change and receipt in the same durable operation. Do not acknowledge `OnRewardGranted` until that commit succeeds.

### Server-side verification (SSV)

A reward contract can require `ServerSideVerified`. In this mode the service refuses to grant unless an injected `IAndroidServerRewardVerifier` returns an authoritative server transaction ID. That transaction ID becomes the global idempotency key, so repeated client callbacks or repeated processing of the same SSV transaction cannot grant twice across sessions.

The verifier is an integration boundary for the game's trusted backend, which must correlate the Google AdMob SSV notification with the ad unit, user/session, and reward transaction. A client callback is not an SSV receipt and must never be treated as one. The current Android ads host ABI does not transport an SSV transaction receipt, and this phase does not claim that the generated Java/Google Mobile Ads bridge or a game backend endpoint has been wired to Google's SSV callback. Production SSV requires that separate Level 2 generated-Android-project configuration and trusted backend endpoint before selecting `ServerSideVerified` in a shipped game.

### Test coverage and boundary

`GPlatformAndroidRewardServiceTests` covers contract validation, exact reward matching, replay handling, storage failure, session-scoped request keys, SSV verifier rejection, and global transaction de-duplication. These are native contract tests; they do not exercise Google SDK SSV callbacks, a remote backend, or a production save database.
