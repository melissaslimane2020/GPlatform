# Android Exporter (Level 2)

The host-side generator extends the existing AssetCooking owner. It is not a second asset registry, cooker, runtime, renderer or editor.

## Executable components

- python/compose_android_export_manifest.py: converts the existing Level 2 gplatform.export-manifest.v1 output plus a versioned Android profile into gplatform.android-export.v1. It preserves the Level 2 dependency closure, calculates its canonical digest, and fingerprints Project.gproj plus all packaged Scene/Timeline documents.
- python/gplatform_android_exporter.py: validates the versioned export manifest, verifies SHA-256/byte sizes, rejects path traversal and ABI-map mismatches, stages a standalone Gradle application project atomically, copies only declared assets/native libraries/shaders, writes device-side runtime/shader manifests, reports toolchain readiness and optionally opens Android Studio.
- native/AndroidAssetProvider.cpp: exposes a bounded C ABI over Android AAssetManager for streaming reads/seeks of packaged `gplatform/` content. It rejects absolute paths, traversal, empty path segments and invalid characters. The generated host opens the packaged runtime manifest; Level 6 still must load Project/Scene/Timeline documents and request assets through this provider.
- schema/gplatform-android-export-manifest.v1.schema.json: JSON Schema 2020-12 for gplatform.android-export.v1.
- schema/gplatform-android-profile.v1.schema.json: versioned Level 10/Android-profile input contract.
- ../Tests/test_android_exporter.py: host-side contract/generator tests using Python 3.10+ standard library only.

## Invocation

First compose the Android manifest from the existing Level 2 project export and a selected Android profile:

python compose_android_export_manifest.py <GPlatformExportManifest.json> <android-profile.json> --asset-root <workspace/assets> --output <workspace/android-export.json>

The export workspace must contain assets/, native/ and shaders/ beneath the Android manifest directory. assets/ is the extracted project root and must contain Project.gproj, Scenes/*.gscene and Timelines/*.gtimeline. The Android profile points to nativeArtifactsRoot=native and shaderArtifactsRoot=shaders. The generated runtime manifest gives each asset, project document, shader and native library its packagedPath.

Then generate the standalone Gradle project:

python gplatform_android_exporter.py <workspace/android-export.json> --output <generated-project>

Open an existing generated project without regenerating or modifying it:

python gplatform_android_exporter.py --open-existing <generated-project>

Open Android Studio only after explicit user action:

python gplatform_android_exporter.py <manifest.json> --output <generated-project> --open-android-studio

ANDROID_STUDIO may point to the executable or installation directory. Otherwise the launcher checks studio on PATH and conventional OS install locations. It starts the IDE with an argument vector and shell=False. The generator never launches an IDE unless --open-android-studio or the non-destructive --open-existing action is explicitly supplied. Missing Android Studio does not block Gradle CLI use.

## Manifest invariants

- roots.* are relative to the manifest directory; every artifact path is relative to its declared root.
- Symlink resolution must remain within the declared root.
- nativeLibraries ABI keys must exactly equal android.abis; every ABI must contain at least one native library.
- Each native library declares a stable artifactId (identical across ABIs), its ABI-specific .so name/path, role and ownerLevel: runtime/6, renderer/5, audio/7, platform/2. Level 5 rendererArtifactIds, Level 6 runtimeArtifactIds and Level 7 audioArtifactIds must exactly match the role-specific artifactId set for every ABI.
- Shader backend must equal the selected renderer backend.
- Every asset/native/shader/project-content artifact has a SHA-256 digest; asset and project-content records also carry byte size. Asset records preserve dependency IDs; contentDocuments include Project.gproj, all scene documents and all timeline documents.
- dependencyClosureSha256 is SHA-256 of UTF-8 bytes for newline-joined lexicographically sorted records. Each record is NUL-joined assetId, path, decimal sizeBytes, sha256, and comma-joined sorted dependency IDs.
- Integration identities are explicit for Levels 2, 5, 6, 7 and 10. No implementation detail is inferred from filenames.

## Cross-level ownership

- Level 2 ProjectExportService produces the generic project manifest and dependency closure. The Android manifest composer adds the explicit Android profile, ABI/runtime artifact map, renderer/shader metadata and cross-level identities. The generator then stages the Gradle project and reports build/toolchain status.
- Level 5 contributes renderer backend/capabilities, native renderer libraries and backend-specific shader artifacts.
- Level 6 contributes runtime API/host contract and native runtime libraries. The generated GameActivity host initializes the Level 2 AssetManager provider, loads the Level 5 renderer and Level 7 audio C ABI artifacts when present, and forwards their native-window/vsync and lifecycle calls. The host does not yet instantiate the canonical Level 6 game session or ask it to consume the asset provider. The generated GameActivity class remains application glue, not the runtime.
- Level 7 contributes native audio backend artifacts.
- Level 10 supplies integration.level10.requestId, invokes the Level 2 CLI asynchronously and presents the report. Its Open in Android Studio action invokes --open-existing only after user consent.

Level 2 does not depend upward on Levels 5/6/7/10. Their artifacts and versions enter through the versioned manifest.

## Toolchain and status

Toolchain discovery is read-only. It checks the JDK major, SDK platform/build-tools directories, exact NDK revision, CMake, the complete generated Gradle Wrapper, its official JAR checksum, the pinned distribution checksum and the AGP declaration. AGP declaration inspection does not prove that the plugin artifact has been resolved; Gradle sync/build remains the authoritative verification. Generation never invokes a globally installed Gradle. It copies the cross-platform launchers and pinned wrapper properties from the template, then obtains the official version-specific Wrapper JAR from services.gradle.org (or a local verified cache), validates its SHA-256 against the repository lock and checks the archive/class contents before staging it. A missing network and cache, an invalid JAR, or any checksum mismatch fails generation atomically. The first Wrapper invocation downloads the Gradle distribution and verifies its separately pinned official SHA-256. Android SDK/NDK/JDK remain external; the Wrapper only removes the requirement for a global Gradle installation. External signing reads GPLATFORM_ANDROID_KEYSTORE, GPLATFORM_ANDROID_KEYSTORE_PASSWORD, GPLATFORM_ANDROID_KEY_ALIAS and GPLATFORM_ANDROID_KEY_PASSWORD from the build environment. The report exposes only readiness, never credential values; no secret belongs in the manifest.

status=generated means manifest validation and atomic project staging succeeded. It does not mean Gradle sync/build, APK/AAB packaging, signing, deployment, rendering, audio or gameplay succeeded. playableRuntimeReady remains false until Level 6 runtime entry composition, Level 5 scene rendering (beyond clear/present), Level 7 audio asset/session integration and Level 2 runtime asset loading are implemented and device-verified.


## Locked Android toolchain

The authoritative version set is \`toolchain/android-toolchain.lock.json\` (\`gplatform.android-toolchain-lock.v1\`). The Android profile and export manifest are rejected when their JDK, Gradle, AGP, NDK, CMake or SDK policy values differ from this lock. Do not update one version independently.

Current reviewed baseline (2026-12-18):

| Component | Locked value | Policy |
|---|---:|---|
| Android Studio | reviewed range \`2026.1.4\` to \`2026.2.3\` (recommended \`2026.2.3\`) | optional for CLI; outside the reviewed range requires a lock review |
| Android Gradle Plugin | \`9.4.0\` | exact |
| Gradle | \`9.6.0\` | exact Wrapper distribution |
| Gradle JDK | \`17\` | exact runtime major |
| compileSdk / targetSdk / minSdk | \`36 / 36 / 29\` | exact profile policy |
| SDK Build-Tools | \`36.0.0\` | exact |
| SDK Platform-Tools | installed compatible release | required |
| SDK Command-line Tools | latest installed | required |
| NDK | \`28.2.13676358\` | exact side-by-side revision |
| CMake | \`3.31.6\` | exact SDK-managed revision |
| GameActivity | \`androidx.games:games-activity:4.4.2\` | exact dependency |

The baseline is internally aligned with the official AGP 9.4 requirements (Gradle 9.6.0, JDK 17, Build-Tools 36.0.0 and default NDK 28.2.13676358). The reviewed Android Studio range is 2026.1.4 through 2026.2.3. The intersection of the official AGP support ranges across that IDE window is AGP 7.1 through 9.4.x, so the locked AGP 9.4.0 remains supported at both ends. The lock records the official compatibility references and review date. A new lock requires a compatibility review, fixture/test updates and a clean build/device validation; the lock alone is not proof of device support.

## JSON Schema enforcement

The Android exporter now validates data at producer/consumer boundaries instead of treating the schema directory as documentation only. The shared `gplatform_android_schema.py` validator applies Draft 2020-12 contracts to Android export profiles/manifests, runtime manifests, toolchain locks/reports, and Vulkan/GLES shader build and artifact reports. It also meta-validates the checked-in schema catalog and resolves repository-local schema references without network retrieval. APA sessions/metrics, GPU and Android Studio Profiler sessions, native-symbol manifests, and visual-comparison reports are validated at their report-write boundaries as well.

Install the pinned validator dependency before invoking these CLI tools or the complete Android test suite:

```sh
python -m pip install -r requirements-schema-validation.txt
python -m unittest discover -s ../Tests -p "test_*.py" -v
```

The manual Android readiness workflow installs the same pinned dependency before toolchain resolution and contract tests. A schema-valid report proves conformance to its data contract; it does not prove a successful Android build or playable runtime.

## Toolchain Resolver

Run a read-only check independently of project generation:

\`\`\`sh
python gplatform_android_toolchain.py --project-dir <generated-project> --output <generated-project>/gplatform-toolchain-report.json --strict
\`\`\`

The resolver emits \`gplatform.android-toolchain-report.v1, validated by `schema/gplatform-android-toolchain-report.v1.schema.json`\`. Each component includes its name, required/detected version, resolved path, resolution source, host OS/architecture, \`compatible\` / \`missing\` / \`incompatible\` status and a remediation instruction. The report also includes the lock version, IDE policy, SDK path provenance and the resolved build policy.

Resolution order:

- Android SDK: generated project's \`local.properties\` (\`sdk.dir\`), \`ANDROID_SDK_ROOT\`, \`ANDROID_HOME\`, Android Studio's saved SDK setting, then the conventional OS path.
- NDK: \`ANDROID_NDK_HOME\` / \`ANDROID_NDK_ROOT\` when set and valid, otherwise the exact side-by-side NDK under the resolved SDK. The \`source.properties\` revision is checked; an environment variable is never trusted merely because it exists.
- CLI Gradle JDK: \`org.gradle.java.home\`, \`JAVA_HOME\`, then \`java\` on PATH. Android Studio Gradle JDK is resolved separately from the project's \`.idea/gradle.xml\` selection and \`.gradle/config.properties\`; when no project override is present, the IDE bundled JBR is reported as its fallback. The CLI JDK, IDE Gradle JDK and IDE JBR are three distinct report components.
- Android Studio: \`ANDROID_STUDIO\`, PATH, then standard installation locations. Its \`product-info.json\` / build metadata is inspected when available.
- CMake, SDK Platform, Build-Tools, Platform-Tools and Command-line Tools are checked at the exact SDK-managed locations required by the lock.

Android Studio and Emulator are optional components for command-line builds. A missing IDE does not make a valid Gradle CLI environment unusable. The Emulator is optional; use a physical device when no matching AVD image is installed. The Gradle Wrapper and declared AGP version are required for a generated project to be marked ready. AGP declaration inspection does not replace Gradle dependency resolution or a successful build.

The resolver does not install packages, download distributions, change PATH, write \`local.properties\`, change IDE preferences, or read signing secrets. It only reports. It does not launch Android Studio.

## JDK runtime, daemon and Java compilation contract

The lock keeps Eclipse Adoptium (Temurin) JDK 17 as the approved Android build baseline and records distinct policies under **jdk.runtime**, **jdk.javaCompiler** and **jdk.androidJava**. The generated project includes **gradle/gradle-daemon-jvm.properties** with **toolchainVersion=17** and **toolchainVendor=ADOPTIUM**. This is Gradle's native Daemon JVM criteria mechanism. It selects the Gradle Daemon JVM independently of the JVM that launches the Wrapper. The file intentionally contains no **toolchainUrl.*** entries and no Foojay resolver plugin: GPlatform does not silently download or provision a JDK.

The selection contract is:

- **JAVA_HOME** (or **java** on PATH when JAVA_HOME is absent) identifies the JVM that launches the Gradle Wrapper client. An explicitly invalid JAVA_HOME is reported as an error and is never silently replaced with PATH Java.
- **gradle/gradle-daemon-jvm.properties** selects the Gradle Daemon feature version. Gradle's Daemon JVM criteria take precedence over **org.gradle.java.home** for the daemon; the resolver therefore does not misreport that daemon-only property as the Wrapper launcher JVM.
- Android Studio's bundled JBR, the IDE's selected Gradle JDK and the CLI launcher JDK are reported as separate components. JBR is for running the IDE and is not automatically treated as the project compiler toolchain.
- The resolver requires an Adoptium/Temurin vendor, verifies runtime major 17, reads **java.vendor** and **os.arch**, checks host/JDK architecture compatibility, and requires a complete JDK containing **javac**, **jar**, **javadoc**, **jarsigner** and **keytool**. The **javac** feature version must match the locked runtime major.
- The Android app explicitly sets Java source and bytecode targets to Java 17 through **compileOptions**. No Kotlin Gradle Plugin is locked and no Kotlin target is inferred. These compiler targets do not change Android API availability, minSdk or ART behavior.

The build orchestrator runs the generated Wrapper's **--version** command before the Android task, validates the reported Launcher JVM and Daemon JVM criteria against the locked feature version, includes the Launcher JVM and declared Daemon JVM criteria in **gradleJvm** in the build report, and preserves the preflight output in the Gradle log. A static criteria-file check alone is not treated as proof of the selected runtime.

**Distribution provenance boundary:** an already-installed JDK does not reveal a trustworthy installer origin or prove its original archive checksum. The report records the vendor and architecture observed from the JVM but explicitly marks distribution integrity as **not-verifiable-from-existing-installation**. Do not interpret this as signed vendor provenance. A hardened CI/release image must separately attest its JDK package using the image/package manager's trusted signature or checksum process before it is approved for release builds.

## Generated Gradle Wrapper and trust chain

Every successful export contains both launchers (`gradlew`, `gradlew.bat`), the locked `gradle-wrapper.properties`, and the official `gradle-wrapper.jar`. The generator does not invoke `gradle` from PATH; Wrapper creation is part of every successful export.

The Wrapper JAR is fetched from the version-specific URL in the lock or restored from the per-user cache. Before staging, the exporter verifies the official SHA-256, ZIP integrity and `org/gradle/wrapper/GradleWrapperMain.class` entry. A bad cache entry is discarded and fetched again. A network failure with no valid cache or any checksum mismatch aborts the atomic export instead of producing a project that only appears buildable.

The Wrapper distribution URL and its separate official SHA-256 are pinned in `gradle-wrapper.properties`. The first Wrapper execution verifies the downloaded distribution before use. Generation may therefore need network access once for the small Wrapper JAR; the first build may need network access once for the Gradle distribution and configured build dependencies. SDK, NDK, JDK and CMake remain separately installed prerequisites.

Build without a globally installed Gradle:

```sh
./gradlew --version
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

On Windows use `gradlew.bat`. The toolchain resolver rejects missing launchers, a missing/corrupt/untrusted Wrapper JAR, a distribution URL/version mismatch, or a missing/mismatched distribution checksum. It does not execute Gradle; a successful Wrapper inspection is not a successful Gradle build.

## SDK Manager installation guidance

Use Android Studio > Settings/Preferences > Languages & Frameworks > Android SDK (SDK Manager) to install only the locked packages: Android SDK Platform 36, Build-Tools 36.0.0, Platform-Tools, Command-line Tools (latest), NDK (Side by side) 28.2.13676358 and CMake 3.31.6. Install Android Emulator and a system image only when using an AVD. The equivalent \`sdkmanager\` package installation is an explicit developer action; the resolver never runs it.

Do not commit SDK/NDK/JDK/IDE installations, local.properties, absolute workstation paths, keystores or signing credentials. The generated project's \`.gitignore\` excludes local.properties and signing keystores.

## Artifact verification and release gate

Build generated projects only through their Gradle Wrapper and the Level 2 build verifier:

```sh
python gplatform_android_build.py --project-dir <generated-project> --variant debug --artifact apk
python gplatform_android_build.py --project-dir <generated-project> --variant release --artifact aab
```

A Release profile must provide an immutable Git source revision (40- or 64-character commit object ID), use signingPolicy=external, and pin build.expectedSigningCertificateSha256 to the approved 64-character SHA-256 signer certificate fingerprint. Release signing credentials are supplied only through the protected build environment. Debug and unsigned keys are rejected for Release.

The verifier checks:
- APK package/applicationId and exact merged permission list using aapt2.
- Every native library declared in nativeLibraries for every selected ABI, plus the GameActivity host library.
- Every packaged ELF PT_LOAD segment, including third-party libraries, for valid alignment and 16 KiB page-size compatibility.
- APK signature/certificate fingerprint and zipalign -P 16; AAB signature and certificate fingerprint using jarsigner/keytool.
- Runtime manifest, archive integrity, ABI payloads, artifact SHA-256 and native debug-symbol archive integrity.
- A deterministic buildId derived from exportId, sourceRevision and artifact SHA-256.

AGP artifacts are resolved from the variant's `output-metadata.json`; the verifier rejects missing, ambiguous or path-escaping metadata rather than guessing an APK/AAB filename. APK and AAB checks require the primary DEX payload. For Release AAB, configure `GPLATFORM_ANDROID_BUNDLETOOL` with an approved bundletool JAR/executable and pin its exact version in `GPLATFORM_ANDROID_BUNDLETOOL_VERSION`. The verifier creates a universal `.apks` set, validates the archive, extracts and verifies `universal.apk` with the ordinary APK checks. bundletool is provisioned separately and is not silently downloaded or version-guessed. This still does not install the APK set or run the game. See [08_Android_SDK_Build_Tools_Production_Integration.md](../IDE/AndroidStudio/DOC/08_Android_SDK_Build_Tools_Production_Integration.md) for the full Build Tools contract.

The build report deliberately sets releaseGate.publicationReady=false and deviceSmokeTest=not-run. Artifact verification is not a device test. Publication remains blocked until a separate device validation records successful install, launch, first rendered gameplay frame, lifecycle/surface recreation, input and audio smoke tests, including a 16 KB page-size environment where applicable. Do not reinterpret status=verified as Play-ready.

See the complete policy and acceptance matrix in ../IDE/AndroidStudio/DOC/06_Production_Quality_Security_and_Release.md.
## Building native Level artifacts with CMake

Before composing the Android manifest, build the owned Level 5 renderer and Level 7 audio libraries for every ABI in the profile. Level 2 provides python/gplatform_android_native_build.py, which uses the locked Toolchain Resolver and root CMake Android target graph. It requires a clean source worktree and a miniaudio include directory (for example, the include directory from the Android vcpkg triplet):

~~~sh
python python/gplatform_android_native_build.py \
  --output <workspace>/native \
  --abi arm64-v8a --abi x86_64 \
  --variant debug \
  --miniaudio-include <vcpkg-installed-android-triplet>/include
~~~

The native build runs one official NDK CMake configure/build per ABI in isolated directories, validates the ELF machine type and 16 KiB PT_LOAD alignment, and writes native/gplatform-native-build-manifest.json with artifact hashes and full logs. Do not reuse one CMake cache across ABIs. The output root must be absent or empty.

Set the Android profile's nativeBuild property to:

~~~json
{
  "enabled": true,
  "manifest": "gplatform-native-build-manifest.json"
}
~~~

Keep nativeArtifactsRoot pointed at native. During manifest composition, Level 2 verifies the native build report, source revision (when pinned by the profile), ABI/variant/minSdk/toolchain agreement, artifact containment and SHA-256/size. It replaces stale profile renderer/audio entries with the freshly built Level 5/7 artifacts and derives their integration artifact IDs. Existing Level 6 runtime artifacts, if supplied by a separately implemented runtime build, are preserved.

Then run the ordinary manifest composition and project generation commands described above. The generated app's AGP CMake target imports the verified .so files from jniLibs, links them to the GameActivity host, and lets AGP package them for each ABI. The application shell still does not constitute a complete game runtime: the current CMake graph does not produce a Level 6 game-session shared library, so playableRuntimeReady remains false until that implementation exists and is device-verified.


## Gradle preBuild native-artifact integrity gate

The generated app registers `verifyGPlatformNativeArtifacts` and makes AGP's `preBuild` depend on it. Before any Android variant proceeds, the task reads the packaged GPlatform runtime manifest and requires an exact ABI-key match, a non-empty declared library list for every ABI, safe canonical paths under `app/src/main/jniLibs`, matching SHA-256 values, and no undeclared or missing `.so` files. This closes the gap between Level 2's verified export manifest and the native payload AGP is about to package. It is a packaging-integrity check, not proof that a shared library loads or that gameplay works on a device.

The gate is intentionally implemented with Gradle's built-in Kotlin DSL/Groovy JSON support and JDK SHA-256 APIs; it adds no third-party Gradle plugin or dependency. Its inputs are declared to Gradle so the verification participates in task up-to-date reasoning. The native CMake artifact production still occurs in the Level 2 native-build stage before manifest composition; the generated Gradle project consumes only the resulting hash-verified payloads. A successful `preBuild` gate does not replace `assemble`, APK/AAB verification, installation or device runtime tests.

## Android Gradle Plugin governance

The generated application uses the single AGP version pinned in `toolchain/android-toolchain.lock.json`. The root build script declares `com.android.application` with `apply false`; the app module applies that plugin without redeclaring its version. Plugin resolution is restricted to Google Maven. Dependency resolution is restricted to Google Maven and Maven Central under `RepositoriesMode.FAIL_ON_PROJECT_REPOS`. The resolver rejects repository drift and module-local AGP version declarations before reporting the generated project as toolchain-ready.

The current lock remains AGP 9.4.0 + Gradle 9.6.0 + JDK 17 + Build Tools 36.0.0. AGP 9.6.0 is not a drop-in update: its official baseline requires Gradle 9.9.3 and Build Tools 37.0.0, and is outside the currently reviewed Android Studio/AGP compatibility window. Any upgrade must update and validate the complete toolchain as one change.

See [07_AGP_Production_Integration.md](../IDE/AndroidStudio/DOC/07_AGP_Production_Integration.md) for the generated-project contract, repository policy, variant ownership and acceptance limits.


## LLDB native debugging and symbol integrity

The Level 2 resolver now reports the NDK-host LLDB launcher (typically `lldb.sh` on Linux/macOS) as the optional
`android-lldb` component, checks matching device-side `lldb-server` binaries for each supported ABI through `android-lldb-server`, and reports the NDK `ndk-stack` entrypoint as
`android-ndk-stack`. It resolves these tools from the exact selected NDK host prebuilt
or NDK root, never from an arbitrary global PATH entry. The LLDB check invokes the NDK launcher with
`--version`; it proves that the host debugger can start, not
that Android Studio can attach to a particular device or that the device-side
debug transport is compatible. ADB availability remains a separate
Platform-Tools check, and an attached device is a runtime/session property.

The generated application template has an explicit Debug-only native debugging
policy: `isDebuggable = true` and `isJniDebuggable = true`. The Release
variant explicitly remains `isDebuggable = false` and requests AGP
`ndk.debugSymbolLevel = "FULL"`. Debug compiler flags retain DWARF data;
Release remains optimized and is not made attachable. Never move the Debug
debuggable settings into the common manifest or Release build type.

After a successful Gradle build, `gplatform_android_build.py` creates
`build-report/native-symbol-manifest-<variant>.json`. This gate is not a
filename-only inventory. It reads each staged ELF shared library, verifies its
ABI machine type, extracts the GNU ELF build ID, finds exactly one matching
symbol file for that ABI, verifies the symbol file's build ID, requires DWARF
`.debug_info`, and records SHA-256 for both files plus the exact source
revision, export ID, packaged APK/AAB SHA-256 and locked AGP/Gradle/JDK/NDK/CMake
versions. Native CMake builds request `-ffile-prefix-map=<checkout>=.` so
project-owned DWARF paths are repository-relative. The verifier does not inspect
all DWARF path strings in third-party symbols, so those archives must be reviewed
before they are shared outside the restricted build environment. Release symbols must come from
the single AGP FULL native-symbol ZIP. Debug symbols are resolved from the
staged, unstripped ABI libraries. Any missing, ambiguous, stale, cross-ABI,
build-ID-mismatched or DWARF-incomplete symbol file fails the build report
instead of being marked ready. The manifest uses relative artifact references
and does not embed source checkout absolute paths.

The verifier can also be run independently:

```sh
python Exporter/python/gplatform_android_symbols.py \
  --libraries-root <generated-project>/app/src/main/jniLibs \
  --symbols-root <generated-project>/app/src/main/jniLibs \
  --variant debug --source-revision <40-or-64-char-git-revision> \
  --export-id <export-id> \
  --output <generated-project>/build-report/native-symbol-manifest-debug.json
```

For Release, pass the exact AGP FULL symbols ZIP as `--symbols-root`, and use
`--variant release`. Re-run with `--verify` to reject drift after the manifest
was created. Keep the symbol ZIP and manifest in a restricted artifact store;
do not publish unstripped binaries, symbol archives, tombstones or LLDB command
history in a public artifact bucket.

Android Studio still owns the interactive Run/Debug configuration. Open the
generated project, select the Debug variant and a debuggable device, then use
Native Only or Dual (Java + Native) debugging as appropriate. Confirm that the
loaded module list contains the expected GPlatform libraries and that a
source-level breakpoint resolves to the matching source revision. The exporter
does not claim that LLDB attach, source stepping, JNI lifecycle debugging or a
physical-device session succeeded merely because the project was generated or
the LLDB executable was found.

The Android build report also exposes a `debugger` object for Level 10:
host LLDB readiness, per-ABI `lldb-server` availability, ADB tool readiness,
symbol-manifest status, and explicit `not-run` states for device attach and
source-level breakpoints. A green host-tool check must never be displayed as a
successful native debug session.

For post-mortem triage, resolve the NDK path from the toolchain report and run
that NDK's `ndk-stack` against a tombstone/logcat dump using the matching
unstripped library directory. Preserve the original tombstone and record the
artifact SHA-256, ELF build IDs, ABI, source revision and export ID. Never
symbolicate with symbols selected only by library filename.


## ADB device and deployment orchestration

`python/gplatform_android_adb.py` is the Level 2 host-side ADB adapter. It resolves the SDK-selected `platform-tools/adb` through the Android Toolchain Resolver and does not fall back to an unrelated global PATH executable. The resolver reports the executable bit, parsed ADB version, typed missing/permission/version diagnostics and the selected binary SHA-256 when readable.

### Supported CLI operations

Run from the Android Exporter Python directory, or set `PYTHONPATH` to that directory:

```sh
python gplatform_android_adb.py devices
python gplatform_android_adb.py device --serial <exact-device-serial>
python gplatform_android_adb.py deploy --serial <exact-device-serial> --apk <validated.apk> --build-report <android-build-report.json> --sha256 <exported-sha256> --package <applicationId> --activity <package/activity> --min-sdk <manifest-minSdk> --export-id <export-id> --build-id <build-id> --variant <debug|profile|release> [--expected-cert-sha256 <manifest-pin>] --report <deployment-report.json>
python gplatform_android_adb.py stop --serial <exact-device-serial> --package <applicationId>
python gplatform_android_adb.py logs --serial <exact-device-serial> --output <logcat.txt>
```

The deploy path requires an explicit serial, APK SHA-256, applicationId and launch component. It verifies ZIP integrity, APK metadata through the locked SDK `aapt2`, package ID/minSdk, ABI compatibility, APK signing, and the expected certificate pin when supplied (mandatory for Release) through the locked `apksigner`. It refuses AAB input: an AAB must first pass the separate approved bundletool/APK-set workflow. It requires the exact Level 2 verified build report and cross-checks its artifact path/hash, variant, export/build IDs, package/version/minSdk and signer before installation. It records the provenance, installs only the named APK, checks Package Manager's `pm path`, launches the explicit Activity with `am start -W`, observes the process PID, and captures Logcat from before install/launch in a bounded in-memory ring buffer. It never clears the shared device log buffer.

The deployment report separates authorization, artifact validation, install, post-install verification, launch and process observation. It deliberately leaves `activityResumed`, `nativeRuntimeInitialized`, `runtimeReady` and `smokeTestPassed` unverified. A process PID is not proof that the GPlatform Game Runtime initialized, loaded a 3D scene, rendered a frame or passed a smoke test.

Additional operations are deliberately narrow: `transfer` only permits app-scoped external storage or `/data/local/tmp/gplatform-test/`; `port` only permits unprivileged TCP ports and explicit forward/reverse add/remove; `stop` uses package-scoped force-stop and is not lifecycle testing. There is no arbitrary shell command interface, no automatic uninstall/clear-data, no automatic wireless pairing, no device auto-selection, and no ADB payload inside the generated game.

### Operational acceptance boundary

The host-side orchestration is implemented, but production acceptance still requires a configured authorized USB device/emulator, successful real install/upgrade, launch and process observation, an explicit Level 6 runtime-ready signal, a Level 5 real-scene render smoke test, Level 7 audio/lifecycle checks, and validation of cancellation/transport loss/cleanup on supported hosts. The current CLI reports process-started/runtime-unverified rather than claiming Production Ready. Split APK installation, bundletool generation, wireless pairing management, instrumentation test execution, Activity-resumed proof, runtime-ready protocol, device-farm scheduling and automatic forward/reverse session cleanup are not yet implemented.


## GameActivity host and Level 6 runtime ABI

Each exported ABI must provide exactly one `libgplatform_runtime.so` native library with role `runtime`. It must export `gplatform_android_runtime_get_api(1)` and return the versioned `GpAndroidRuntimeApiV1` table declared in Level 6's `AndroidGameSessionApi.h`. The host validates the table size, ABI version and required callbacks before allowing the game session to start. The library receives the GameActivity `android_app` and Android `AAssetManager` as borrowed handles and must not retain either beyond its destroy callback.

The generated host copies the Level 6 lifecycle/coordinator/API headers, uses the pinned GameActivity AAR's Prefab static library and native glue, and routes app commands, window generations, focus, buffered key/motion events and display metrics through the single GameActivity glue thread. It drains `android_input_buffer` with `android_app_swap_input_buffers()`, orders key and motion events by their monotonic event timestamps, then clears both queues. It does not use the legacy NDK event-object callback model. Input payloads are stack-owned and must be copied or queued by the runtime before the callback returns. The host does not create a second event loop. The runtime must return success from `advance_frame` while progressing through startup/loading; `is_ready` becomes true only after required startup content is ready. The host emits `GPLATFORM_ANDROID_RUNTIME_READY` only after a successful scheduled frame and an explicit positive `is_ready` result.

The runtime ABI is an integration contract, not a runtime implementation. This repository does not yet ship the game-specific `libgplatform_runtime.so` that loads the exported scene and instantiates `GameSessionController`. The current Level 5 Android renderer C ABI clears and presents its surface but does not render a GPlatform scene. A successful export, Activity launch, process start or clear-surface frame therefore remains distinct from playable-runtime and first-gameplay-frame acceptance.

## Android Emulator lifecycle orchestration

`python/gplatform_android_emulator.py` owns Emulator binary validation, installed system-image inventory, versioned profile resolution, explicit AVD provisioning, isolated Emulator process startup, ADB serial selection, guest boot readiness and process ownership. It delegates ADB operations to the existing `gplatform_android_adb.py`; it does not create a second ADB server manager or stop the shared ADB server.

The profile catalog is `profiles/android-emulator-profiles.v1.json`. Profiles are requirements, not claims that the named SDK system image or AVD exists. The orchestrator never downloads SDK packages. Install the exact image using SDK Manager, then explicitly provision a missing AVD:

```sh
python gplatform_android_emulator.py inventory
python gplatform_android_emulator.py provision --profile phone-current-api36-x86_64
python gplatform_android_emulator.py start --profile phone-current-api36-x86_64 --session-file .gplatform/emulator-session.json
python gplatform_android_emulator.py stop --session-file .gplatform/emulator-session.json
```

Start selects a free Emulator console/ADB port pair, launches the chosen AVD with argument-vector execution, disables snapshot load/save for the session, waits for the matching explicit ADB serial and verifies `sys.boot_completed`, guest API and primary ABI. The session record binds the process PID to its executable, AVD and port. Stop signals only a process whose live command line matches that record; stale/mismatched ownership fails closed. AVD userdata and the global ADB server are never deleted or stopped.

The `deploy` subcommand consumes a saved owned session and calls the existing ADB artifact verifier/installer with the exact session serial. It updates the session with install and launch evidence while keeping Runtime readiness and test-suite execution as `NOT_RUN`. Each AVD is protected by an exclusive session lock in the AVD home; concurrent GPlatform sessions cannot share the same userdata, and stale/unverifiable locks fail closed.

The session deliberately reports `runtimeReady` and `testSuite` as `NOT_RUN`. The current Level 6 host still lacks a production Runtime-ready/first-frame event contract, and ADB's process observation is not equivalent to gameplay readiness. The selected Emulator GPU flag is also not represented as the actual Level 5 renderer/backend. See `ANDROID_EMULATOR.md` for the complete command contract, safety boundaries and acceptance limits.

## Backend-specific Android shader cooking

Vulkan and OpenGL ES use different artifact contracts. Do not send GLES source through the Vulkan glslc pipeline.

### Vulkan AOT

Use gplatform_android_shader_pipeline.py with the locked NDK/Vulkan toolchain to produce .spv artifacts, spirv-val validation, SPIRV-Cross reflection, and a content-addressed report. The report status is validated; this means the host-side SPIR-V and reflection stages passed, not that a device pipeline was created.

### OpenGL ES 3.0 source preparation

Create a manifest matching schema/gplatform-android-gles-shader-build.v1.schema.json:

```json
{
  "schema": "gplatform.android-gles-shader-build.v1",
  "projectRoot": ".",
  "includeDirectories": ["Shaders/Common"],
  "variants": [
    {
      "id": "basic_vertex",
      "backend": "opengles",
      "source": "Shaders/GLES/basic.vert",
      "stage": "vert",
      "entryPoint": "main",
      "defines": {"QUALITY_TIER": 2},
      "requiredCapabilities": []
    },
    {
      "id": "basic_fragment",
      "backend": "opengles",
      "source": "Shaders/GLES/basic.frag",
      "stage": "frag",
      "entryPoint": "main"
    }
  ]
}
```

Run:

```sh
python gplatform_android_gles_shader_pipeline.py path/to/gles-shader-build.json \
  --output-dir build/android-shaders/gles \
  --cache-dir build/shader-cache/gles \
  --output-manifest build/android-shaders/gles-artifacts.json
```

The current baseline is GLSL ES 3.00 (#version 300 es) with explicit vertex/fragment stages and main entry point. Includes are expanded by the host cooker after path/cycle checks; defines are injected after #version. The cooker performs UTF-8, version, entry-point, delimiter and dependency checks and emits .glsl source artifacts. Its report status is source-prepared and validationLevel=source-policy-only; it deliberately does not claim driver compilation or link success. The GLES driver must compile/link packaged sources on the target device.

Set the Android profile renderer.backend to opengles, shaderBuild.report to the generated GLES report, and shaderBuild.artifactRoot to its output directory. compose_android_export_manifest.py verifies report schema/status, backend, source revision for Profile/Release, artifact hashes/sizes, language/stage/target, and dependency metadata before packaging. The Android exporter rechecks artifact integrity and packages GLSL ES source, never SPIR-V, for this backend.

The Level 5 renderer C ABI exposes runtime GLES compile/link and Vulkan shader-module creation. These operations are not pipeline creation: full Vulkan graphics/compute pipelines, descriptor/pipeline ABI validation, variant selection, GLES program caching, and physical-device rendering qualification remain separate acceptance gates.

### Level 5 shader interface ABI contract (Vulkan)

Every Vulkan shader variant must declare an interfaceContract path in the build manifest. The contract follows Level 5 schema gplatform.shader-interface-contract.v1 and binds shaderId, backend, stage, entry point, engineShaderAbiVersion, required capabilities, expectedReflection and expectedInterfaceHash. The host pipeline compares the complete SPIRV-Cross reflection object to expectedReflection and independently recomputes the canonical interface hash. A mismatch fails before the SPIR-V artifact is published. The contract file SHA-256 and ABI version participate in the content-addressed build key and are copied into the Android export metadata.

This is a build-time ABI check, not a substitute for device pipeline creation. The current Level 5 selector consumes the engine ABI version and interface hash for Vulkan variant selection. GLES driver reflection is not yet normalized to this contract and is therefore rejected by the selector rather than being accepted on declared metadata alone.
