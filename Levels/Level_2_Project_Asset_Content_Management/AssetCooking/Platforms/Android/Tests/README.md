# Android Export Tests

Host-side tests are registered with CTest when Python 3.10 or newer is available. They use only the Python standard library and do not require Android Studio, SDK/NDK or a device.

The contract suite covers export manifest composition, Gradle project generation, asset hashes/dependency closure, path safety, ABI/renderer compatibility, toolchain discovery, Wrapper download/cache integrity, wrapper binary and distribution checksum validation, artifact inspection primitives and Android diagnostics template invariants.

Device tests remain separate and must explicitly report NOT RUN when no configured device exists. A static template contract test does not prove Android Gradle compilation, LLDB attach, native crash symbolication, renderer/audio telemetry or a real-device performance result.

The Wrapper download tests use deterministic in-memory ZIP fixtures and a mocked official endpoint. They verify checksum acceptance/rejection without depending on network availability or a globally installed Gradle. A real generated-project Gradle invocation remains an environment integration test and must be recorded separately.
The Android native build suite also covers per-ABI CMake orchestration contracts, source-revision cleanliness, ELF machine selection, 16 KiB load alignment, artifact hashes and the Level 2 manifest-composition handoff for generated Level 5 renderer and Level 7 audio outputs. These host-side fixture tests do not substitute for an actual NDK configure/build. Run test_android_native_build.py alongside the exporter, toolchain, build and diagnostics suites.

The AGP governance tests also verify the exact plugin/dependency repository allowlists, reject Gradle Plugin Portal and Maven Local drift, require a single root-pinned `com.android.application` version, and confirm that the generated application module applies that root plugin without redeclaring its version. These are static contract checks; they do not replace a real Gradle configuration or dependency-resolution run.

## Android SDK Build Tools and artifact verification

The Android host tests also cover Build Tools package revision and executable resolution, AGP `output-metadata.json` artifact discovery, DEX presence, bundletool APK-set gating, and hash verification of packaged game assets, project documents, shaders and native libraries. These are host-side contract tests; they do not replace an SDK-backed Gradle build or device validation.

For Release AAB verification, configure `GPLATFORM_ANDROID_BUNDLETOOL` with the approved bundletool JAR or executable and set `GPLATFORM_ANDROID_BUNDLETOOL_VERSION` to its exact version. The build verifier will fail closed when the tool is not configured rather than silently skipping APK-set generation.

## LLDB and native symbol tests

Run the ABI/build-ID/DWARF symbol-manifest tests with:

```sh
python -m unittest discover -s Tests -p "test_android_symbols.py" -v
python -m unittest discover -s Tests -p "test_android_toolchain.py" -v
python -m unittest discover -s Tests -p "test_android_build.py" -v
```

The symbol tests synthesize ELF64 files and verify ABI machine identity, GNU build-ID equality, DWARF debug-info presence, SHA-256 binding and stale-symbol rejection. Toolchain tests verify the NDK LLDB host launcher, per-ABI lldb-server and ndk-stack discovery, plus fail-closed diagnostics when the host debugger is absent. Build tests verify that packaged Debug and Profile APKs are debuggable while Release APKs are not. These deterministic host-side tests do not prove Android Studio attach, device-side lldb-server operation, source stepping in a live process, or symbolication of a production tombstone. Those remain explicit device/integration acceptance gates.

## ADB orchestration contract tests

CMake registers this suite as `GPlatform.AndroidAdbOrchestrator` whenever Python 3.10+ is available. Run the ADB host-side tests directly with:

```sh
python -m unittest discover -s Tests -p "test_android_adb.py" -v
```

The suite covers verified build-report binding to APK path/hash/variant/export/build IDs/package/version/minSdk/signer, Debug/Profile versus Release debuggable manifest enforcement, APK hash/ABI inventory, rejection of AAB input, package/component validation, API/ABI gates, explicit device-state handling, transfer path allowlists, port range restrictions, serial validation and first-frame/runtime-ready marker detection. These deterministic tests do not execute a real ADB server or prove USB authorization, package installation, Android Activity launch, Logcat behavior on a physical device, runtime readiness or gameplay.

## Android Emulator orchestration contract tests

CMake registers `GPlatform.AndroidEmulatorOrchestrator`. Run the suite directly with:

```sh
python -m unittest discover -s Tests -p "test_android_emulator.py" -v
```

The deterministic tests cover profile catalog validation, installed system-image package metadata, fail-closed missing-image handling, boot/API/ABI readiness, hypervisor diagnostic parsing, port allocation policy, exclusive AVD session locks, session-bound APK deployment, and refusal to signal a process without matching session ownership evidence. These tests do not boot an installed Android Emulator, validate host hypervisor acceleration, provision an AVD, install a game, or prove Runtime/first-frame readiness. Those remain environment/device integration gates.

## Vulkan shader AOT pipeline

Run the host-side ShaderPipeline contract suite with:

```sh
python -m unittest discover -s Tests -p "test_android_shader_pipeline.py" -v
```

The suite uses fake, isolated host tools and does not download or require an installed NDK/Vulkan SDK. It covers the locked NDK revision gate, Vulkan-only backend selection, safe source/include resolution, missing includes and include cycles, content-addressed cache reuse/invalidation/tamper rejection, SPIR-V header checks, validator failure, reflection JSON validation and artifact metadata. A passing fixture suite does not prove that a real glslc/spirv-val/spirv-cross installation is compatible or that a physical Android GPU accepts the generated shader/pipeline. Run the pipeline against the approved host toolchain and follow with real-device renderer tests.
## Android GPU Inspector profiling session tests

CMake registers `GPlatform.AndroidGPUProfiling` and
`GPlatform.AndroidGradleContract` when Python 3.10+ is available. Run the
session manager tests directly with:

```sh
python -m unittest discover -s Tests -p "test_android_gpu_profiling.py" -v
python -m unittest discover -s Tests -p "test_android_gradle_contract.py" -v
```

The AGI host-side suite covers explicit serial selection, authorization and
Android API gates, debuggable Profile preflight, executable hashing without
assuming undocumented AGI CLI flags, explicit driver-validation attestation,
trace workspace/hash binding, device-bound cleanup, and restoration that
leaves externally changed GPU settings untouched. The Gradle contract suite
checks that Profile inherits Release-like optimization while remaining
debuggable and separate from Release policy. These are deterministic host
contracts; they do not run AGI, validate a real GPU driver, capture a device
trace, parse proprietary trace contents, or replace physical-device acceptance.


## Android Performance Analyzer and visual baseline tests

CMake registers GPlatform.AndroidAPAProvider and
GPlatform.AndroidVisualBaseline. Run both deterministic host suites directly:

\`\`\`sh
python -m unittest discover -s Tests -p "test_android_apa_provider.py" -v
python -m unittest discover -s Tests -p "test_android_visual_baseline.py" -v
python -m unittest discover -s Tests -p "test_android_adb.py" -v
\`\`\`

The APA provider suite verifies executable identity, Profile APK and
runtime-ready deployment provenance, device/session binding, trace and metrics
hashes, optional GPU/power metric coverage, A/B regression thresholds, and
completed-session/trace hash binding to the same physical device across distinct builds. The
ADB suite includes explicit-device screenshot capture, PNG signature/dimension
checks and report-driven Profile deployment. The visual suite synthesizes PNG
fixtures to exercise identical-image acceptance, changed-pixel regression,
dimension mismatch, CRC corruption and unsupported interlacing. None of these
host tests claims that APA was launched, a Perfetto trace was recorded, or a
physical Android display/GPU/thermal profile was measured. Device acceptance
must retain actual session sidecars, exported traces, normalized metrics,
screenshots and comparison reports.
