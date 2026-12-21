# Android Level 2 test layers

Android exporter tests intentionally separate export contracts from native compilation, Android Gradle packaging, and device behavior. A passing test in one layer must not be reported as proof that a later layer passed.

## 1. Export contract tests

`test_android_exporter.py` verifies manifest validation, generated Gradle dependencies, Manifest metadata, generated Java/JSON content, and exporter safety rules. These are fast Python tests. They do **not** compile Java, resolve the Google SDK, or execute Android code.

`test_android_admob_bridge_contract.py` adds SDK-independent static checks for the generated GMA Next-Gen Java bridge: format-specific load callback types, the four-argument reward callback and both call sites, request-generation guards on SDK events, teardown invalidation order, and stale Activity presentation rejection. These checks catch source-contract regressions but do not replace the Gradle Java compiler test below.

Run the Level 2 Android Python tests with:

```powershell
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_*.py" -v
```

The Android SDK/Gradle integration test is skipped in this default run unless explicitly enabled.

## 2. Level 6 native Ads Runtime tests

The Ads state machine and its C ABI host adapter have a native CTest target. Build and run that exact target from the repository root:

```powershell
cmake -S Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime -B build/android-ads-tests -DBUILD_TESTING=ON
cmake --build build/android-ads-tests --config Release --target GPlatformAndroidAdsRuntimeTests
ctest --test-dir build/android-ads-tests -C Release -R "^GPlatformAndroidAdsRuntimeTests$" --output-on-failure
```

This is host-native C++ coverage. It verifies Level 6 policy and the C ABI payload mapping through the test fakes. It does not execute JNI, Java, a JavaVM, the Google SDK, or an Android Activity. Keep the C ABI contract result separate from Android instrumentation results.

## 3. Generated AdMob Android Gradle integration

`test_android_admob_java_compile.py` creates a real AdMob-enabled Android export and uses the generated project's pinned Gradle Wrapper. It now executes these Gradle tasks in one build:

```text
:app:processDebugMainManifest
:app:compileDebugJavaWithJavac
:app:compileDebugAndroidTestJavaWithJavac
:app:assembleDebug
```

The test verifies that Gradle produces a merged manifest retaining the exported game Activity and launcher intent, compiles the generated `GPlatformAdMobBridge.java` and generated Android instrumentation test sources against the Android and Google SDK dependencies, and emits a non-empty debug APK. This catches manifest merger, Java type/API, native CMake/NDK, and packaging failures exercised by the generated debug build. The generated instrumentation suite covers consent-status classification, UMP debug-geography mapping, Privacy Options availability state, and accessibility/lifecycle behavior using deterministic local state.

Prerequisites:

- JDK compatible with the pinned Android Gradle Plugin.
- Android SDK with the manifest's pinned compile SDK and Build Tools installed.
- The pinned NDK and CMake packages required by the generated native app.
- Network access for the first Gradle distribution and Maven dependency resolution, unless they are already cached.
- A valid `ANDROID_SDK_ROOT` or `ANDROID_HOME`.

Enable the test explicitly in PowerShell:

```powershell
$env:GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE = "1"
$env:ANDROID_SDK_ROOT = "C:\Android\Sdk"
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_android_admob_java_compile.py" -v
```

The test does not require Android Studio, an emulator, a device, or live ad inventory for Java compilation and APK assembly. To run the generated instrumentation tests on an already connected emulator/device, additionally set `GPLATFORM_ANDROID_ADMOB_INSTRUMENTATION=1`; the test then invokes `:app:connectedDebugAndroidTest` and fails on instrumentation errors:

```powershell
$env:GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE = "1"
$env:GPLATFORM_ANDROID_ADMOB_INSTRUMENTATION = "1"
$env:ANDROID_SDK_ROOT = "C:\\Android\\Sdk"
adb devices
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_android_admob_java_compile.py" -v
```

A successful build proves build-time integration. A successful connected instrumentation run proves only the deterministic local Java/UI assertions it executes. Neither proves that GMA initializes or that UMP receives and persists live consent correctly. The live SDK/device acceptance matrix remains separate.

## 4. Android device and live SDK behavior

The following remain device/runtime acceptance checks and must not be inferred from Python, CTest, Java compilation, manifest merge, or APK assembly:

- GMA initialization and adapter readiness on Android.
- UMP consent information update, consent form presentation, and consent-state transitions.
- Privacy Options entry-point visibility and the real UMP privacy form.
- Loading and presenting each configured ad format with Google test ad units.
- Java-to-native JNI callbacks, including loaded, failed, shown, dismissed, reward, consent, and SDK initialization events.
- Reward delivery into the real Level 6 game/session event consumer, including duplicate and stale callback rejection.
- Activity pause/resume/destroy, configuration changes, and teardown while SDK callbacks are pending.

These require an Android instrumentation or device test layer using the generated application, real Java bridge, native runtime library, and controlled test ad units. The native C++ tests that construct `GpAndroidAdEventV1` directly test C ABI mapping, not JNI transport. Do not report runtime/device rows as PASS until the corresponding evidence is captured from an emulator or physical device.
