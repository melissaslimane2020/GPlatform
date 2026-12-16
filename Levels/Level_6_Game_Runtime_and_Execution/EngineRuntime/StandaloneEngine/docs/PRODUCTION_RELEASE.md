# Engine production integration and release operations

## Production verification gate

Run from the Engine source directory:

```sh
python3 tools/verify_engine.py --source . --build ../Engine-prod-linux --config Release --jobs 4 --repeat 3
```


The fail-closed host gate records the source revision, configures and builds all Engine targets, inventories CTest, requires Unit/Integration/Concurrency/Stress/Failure Recovery/Security categories, runs the full suite, installs the library and CMake package into a clean prefix, then builds and executes a separate consumer using only find_package(Engine CONFIG REQUIRED) and Engine::Engine. It writes an atomic JSON report with command outcomes, test inventory, host/toolchain, package paths, ABI scope, and failure reasons. Exit code zero is returned only if every stage succeeds.

Separate build directories are required for sanitizers:

```sh
python3 tools/verify_engine.py --build ../Engine-prod-asan --config Debug --sanitizer address --repeat 3
python3 tools/verify_engine.py --build ../Engine-prod-asan-ubsan --config Debug --sanitizer address-undefined --repeat 3
python3 tools/verify_engine.py --build ../Engine-prod-tsan --config Debug --sanitizer thread --repeat 3
python3 tools/verify_engine.py --build ../Engine-prod-fuzz --config RelWithDebInfo --fuzz
```


Fuzz mode requires Clang/libFuzzer and cannot be combined with the sanitizer selector. Run this gate natively on Linux and Windows. Cross-compilation is not equivalent to executing tests on the target OS.

## Cross-subsystem integration contract

```text
EngineRuntime
  ├── injects the central MemoryManager into each ISubsystem before initialize()
  ├── owns ThreadPool, EventBus, AdvancedEventBus, Clock and RuntimeObservability
  ├── initializes and starts subsystems in dependency order
  ├── ticks active subsystems and routes events
  └── stops/shuts down subsystems and worker/event services
```


The production integration test exercises subsystem registration/lifecycle, MemoryManager injection and allocation accounting, EventBus delivery during a runtime tick, ThreadPool task execution, observability access, and shutdown cleanup. The installed-consumer smoke test repeats a real runtime/event/task/memory path while linking against the installed Engine::Engine target, not the in-tree target.

These tests prove only the paths they execute. They do not prove every subsystem combination, GPU/device integration, or every application workload.

## API and plugin ABI contracts

- EngineApiVersion is the public source/API compatibility version. Its range is half-open (minimum inclusive, maximum exclusive). Invalid ranges and major-version mismatches are rejected. Bump MAJOR for breaking API changes, MINOR for backward-compatible additions, and PATCH for compatible fixes.
- CMake package version compatibility is generated from project(Engine VERSION ...) with SameMajorVersion. Keep the project version and kEngineApiVersion synchronized for each release.
- PluginAbiDescriptor validates descriptor size, ABI major/minor, minimum host minor, and a fingerprint that distinguishes compiler family, standard-library ABI, OS, architecture, and pointer width.
- Only the documented C entry point and fixed-width descriptor cross the plugin boundary. Do not pass STL containers, C++ ownership objects, exceptions, or compiler-managed objects across it.
- Source API compatibility is not binary plugin compatibility. Plugin ABI matching is intentionally stricter.
- Dynamic plugin tests load real shared libraries and exercise compatible/incompatible descriptors, reload rejection, lease preservation, concurrency, recovery, and security.

A single-host run does not prove binary compatibility across compiler versions, standard libraries, CRT configurations, operating systems, architectures, or compiler flags. Publish plugins separately for each supported ABI fingerprint and reject mismatches at load time.

## Platform qualification

Run the production gate natively on each supported desktop platform and retain each JSON report.

For Android arm64 cross-compilation with the NDK:

```sh
cmake -S . -B ../Engine-android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-26 \
  -DENGINE_BUILD_TESTS=OFF \
  -DENGINE_BUILD_EXAMPLES=OFF \
  -DCMAKE_BUILD_TYPE=Release
cmake --build ../Engine-android-arm64 --config Release --parallel 4
cmake --install ../Engine-android-arm64 --prefix ../Engine-android-arm64/package-install
```


This procedure cross-compiles and installs the package; it does not prove execution on an Android device. Device qualification requires an Android-native test harness and an actual device/emulator run. Do not mark Android production-ready based only on the cross-build.

## Diagnostics, update, and rollback

The release utility stores immutable versioned package snapshots, checks every file with SHA-256, refuses to overwrite an existing release ID, serializes mutating operations with an exclusive lock, and changes CURRENT/PREVIOUS pointers atomically.

Stage the installed package:

```sh
python3 tools/engine_release.py stage \
  --package ../Engine-prod-linux/package-install \
  --root ../GPlatform-releases \
  --version 0.2.0 \
  --target linux-x86_64 \
  --revision "$(git rev-parse HEAD)"
```


Verify and activate:

```sh
python3 tools/engine_release.py verify --root ../GPlatform-releases --release-id 0.2.0-linux-x86_64
python3 tools/engine_release.py activate --root ../GPlatform-releases --release-id 0.2.0-linux-x86_64
python3 tools/engine_release.py diagnose --root ../GPlatform-releases
```


Rollback to the previously activated, checksum-verified release:

```sh
python3 tools/engine_release.py rollback --root ../GPlatform-releases
python3 tools/engine_release.py diagnose --root ../GPlatform-releases
```


diagnose reports host architecture, Python/CMake/CTest discovery, current and previous release pointers, and integrity status. verify checks the file inventory, sizes, SHA-256 digests, public umbrella header, CMake package config, and Engine library. Unit tests cover staging, duplicate protection, checksum corruption, activation, and rollback.

Operational limits:
- SHA-256 detects changes relative to the manifest; it is not a digital signature and does not authenticate the manifest producer.
- CURRENT/PREVIOUS are release-store pointers. The tool does not stop/restart a running application, migrate external data, reverse database changes, or guarantee rollback of user state.
- If a process crashes while a release lock exists, inspect the lock owner and process state before manually removing a stale lock. Never remove an active lock.
- Retain older release directories through the rollback window. The utility intentionally does not garbage-collect releases.
- Stage only packages from a successful production verification report. Retain the report, source revision, target triple, and manifest as release evidence.

## Qualification limits

A PASS proves the recorded single-host build, tests, install/export, and installed-consumer smoke test only. It is not a signed attestation, SBOM, vulnerability audit, certification, complete binary ABI proof, or cross-platform qualification. Native Windows/Linux runs and Android device execution remain separate release gates.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
