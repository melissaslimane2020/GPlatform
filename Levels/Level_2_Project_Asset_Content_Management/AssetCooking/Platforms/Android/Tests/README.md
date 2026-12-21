# Android Level 2 test layers

Android exporter tests intentionally separate export contracts from compilation and device behavior. A passing test in one layer must not be reported as proof that a later layer passed.

## 1. Export contract tests

`test_android_exporter.py` verifies manifest validation, generated Gradle dependencies, Manifest metadata, generated Java/JSON content, and exporter safety rules. These are fast Python tests. They do **not** compile Java, resolve the Google SDK, or execute Android code.

Run the Level 2 Android Python tests with:

```powershell
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_*.py" -v
```

The Android SDK compilation test is skipped in this default run.

## 2. Generated AdMob Java compilation

`test_android_admob_java_compile.py` creates a real AdMob-enabled Android export, installs the repository-pinned Gradle Wrapper, resolves the pinned Android Gradle Plugin, Google Mobile Ads SDK, and UMP dependencies, then runs:

```text
:app:compileDebugJavaWithJavac
```

This compiles the generated `GPlatformAdMobBridge.java` against the Android platform and the actual locked Google SDK artifacts. It detects Java syntax, type, method-signature, and SDK API incompatibilities that source-text assertions cannot detect.

Prerequisites:

- JDK compatible with the pinned Android Gradle Plugin.
- Android SDK with the manifest's pinned compile SDK and Build Tools installed.
- Network access for the first Gradle distribution and Maven dependency resolution, unless they are already cached.
- A valid `ANDROID_SDK_ROOT` or `ANDROID_HOME`.

Enable the test explicitly in PowerShell:

```powershell
$env:GPLATFORM_ANDROID_ADMOB_JAVA_COMPILE = "1"
$env:ANDROID_SDK_ROOT = "C:\Android\Sdk"
python -m unittest discover -s Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Tests -p "test_android_admob_java_compile.py" -v
```

The test uses the generated project's Gradle Wrapper and does not require Android Studio, an emulator, a device, or live ad inventory.

## 3. Device and live SDK behavior

Java compilation does not prove UMP consent behavior, SDK initialization at runtime, ad loading, presentation, callbacks, or reward delivery. Those require instrumentation/device tests and, where applicable, Google test ad units. Keep those results separate from both export-contract and Java-compilation results.
