# AdMob Android Runtime Bootstrap (Phase 2)

## Scope

Level 2 Android Exporter conditionally wires Google Mobile Ads Next-Gen and Google User Messaging Platform (UMP) into generated Android projects. This phase performs consent collection and SDK initialization only. It does not load, display, or claim support for any ad format. Level 10 Studio UI remains out of scope.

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

The bridge exposes `canRequestAds()`, `isSdkInitialized()`, `isPrivacyOptionsRequired()`, and `showPrivacyOptionsForm(...)`. A future Level 6 ad loader must require both `canRequestAds()` and `isSdkInitialized()` before any ad request. When UMP requires a privacy-options entry point, the application must expose a visible and interactive control that calls `showPrivacyOptionsForm(...)`.

## Non-AdMob exports

When `ads` is absent, generated projects contain no AdMob/UMP Gradle dependencies, no AdMob App ID metadata, no AdMob bridge class, and no Activity bootstrap call.

## Verification boundary

Exporter tests cover conditional dependencies, Manifest metadata, bridge generation, and UMP-before-GMA ordering. A device build and consent-flow test still need to be run on an Android SDK-equipped machine. Until that verification is complete, this bootstrap is not a claim that ad-format support is ready.

## Phase 3 runtime hand-off

The generated runtime manifest now carries the validated `ads` configuration when enabled. Level 6 consumes unit keys and reward contracts through its versioned Android ads API; the GameActivity host bridges that API to the generated Java GMA adapter and forwards asynchronous events back to the runtime. Format-specific loading and presentation lifecycle are documented in `Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/Docs/ANDROID_ADS_RUNTIME.md`.

The native host contract and Level 6 state machine are implemented with host-side tests. Android Gradle compilation and real-device consent/ad lifecycle verification remain required before treating the integration as production-ready.
