# Stress and Sanitizer Testing

GPlatform currently targets Windows 10/11 x64 and MSVC/Visual Studio 2022. These tests are opt-in and run locally; they do not require or invoke GitHub Actions.

## Build and run

From an x64 Visual Studio Developer PowerShell:

```powershell
cmake -S . -B build-stress -A x64 -DGPLATFORM_BUILD_STRESS_TESTS=ON
cmake --build build-stress --config RelWithDebInfo --target GPlatformStressTests GPlatformECSStressIntegrationTests
ctest --test-dir build-stress -C RelWithDebInfo --output-on-failure
```

The CTest registration runs the bounded smoke profile. Run the executable directly for larger profiles:

```powershell
./build-stress/RelWithDebInfo/GPlatformStressTests.exe --profile standard
./build-stress/RelWithDebInfo/GPlatformStressTests.exe --profile heavy
./build-stress/RelWithDebInfo/GPlatformStressTests.exe --profile soak
./build-stress/RelWithDebInfo/GPlatformStressTests.exe --profile standard --duration-seconds 90
```

Profiles control worker/producers, task volume, lifecycle cycles, event dispatch, resource cache contention, entity count, scene lifecycle count, and soak duration. The duration override is bounded to 1–86400 seconds. Tests use latches and explicit synchronization rather than timing sleeps.

## Coverage implemented by GPlatformStressTests

- EngineRuntime: repeated real initialize/shutdown, lifecycle event delivery, job draining, and idempotent shutdown.\n- JobSystem: repeated start/shutdown/restart, duplicate-start rejection, concurrent submit racing shutdown, admission closure, and drain of every accepted task.
- EventBus: concurrent publication with subscription/unsubscription churn.
- ResourceManager: concurrent cache access, shared instance identity, load event count, unload while shared ownership remains, and failed-loader cleanup.
- World/ECS smoke coverage: bulk entity/component creation, query integrity, repeated destruction and duplicate-destroy rejection.
- Dedicated ECS integration target (`GPlatformECSStressIntegrationTests`): 12,000-entity/component stress, filtered archetype queries, scheduler execution/observer and enable/disable lifecycle, generation-safe handles, change-journal batching/acknowledgement, ownership/dependency validation, world serialization with transactional corrupt-input rejection, and parallel stress across independent worlds.
- SceneManager: repeated New/Save/Open/Close lifecycle using real scene serialization.
- Memory: LinearArena allocation/reset and PoolAllocator exhaustion/release.
- Soak: repeated real JobSystem batches for a configurable duration.
- Process diagnostics: working-set/peak working-set bytes and process thread count where Windows reports them.

These are integration stress tests of the listed existing engine services. They do not claim to test GPU device loss, D3D11 resource creation/destruction, audio device lifecycle, Android/Linux, networking, or engine-wide EngineRuntime lifecycle; those are outside the current repository platform/runtime coverage.

## Sanitizer support and limits

Configure with:

```powershell
cmake -S . -B build-asan -A x64 -DGPLATFORM_BUILD_STRESS_TESTS=ON -DGPLATFORM_SANITIZER=ADDRESS
cmake --build build-asan --config RelWithDebInfo --target GPlatformStressTests GPlatformECSStressIntegrationTests
ctest --test-dir build-asan -C RelWithDebInfo --output-on-failure
```

`ADDRESS` enables Microsoft's AddressSanitizer instrumentation for the GPlatform runtime and stress-test target. The sanitizer configuration uses the dynamic MSVC CRT as required by the AddressSanitizer configuration; the default non-sanitized build retains the project's existing static CRT policy.

**Important toolchain limits:** the repository's supported MSVC toolchain does not provide ThreadSanitizer, MemorySanitizer, or a general UndefinedBehaviorSanitizer configuration equivalent to Clang on supported Unix platforms. This change does not pretend those tools are enabled. Windows ThreadSanitizer and MemorySanitizer are not claimed. AddressSanitizer does not prove absence of data races; concurrency tests provide behavioral stress coverage, not a formal race-freedom proof.

## Failure injection and metrics boundaries

The current tests exercise deterministic failure paths exposed by existing APIs: rejected submissions after shutdown, failed resource loaders, allocator exhaustion, and duplicate lifecycle operations. They do not replace global allocation, OS thread creation, or D3D/audio APIs to simulate arbitrary low-level failures. Working-set values are process-level Windows measurements and can include allocator/runtime caches; they are diagnostics, not leak-proof acceptance thresholds. A successful run reports its profile, each passed suite, process memory/thread metrics when available, and total duration.

## Platform status

- Windows x64 / MSVC: target platform for this test executable and AddressSanitizer option.
- Android: not supported by the current root CMake project; no Android test result is implied.
- Linux: explicitly rejected by the current root CMake project; no Linux test result is implied.
- D3D11 GPU lifecycle: not covered by these headless core stress tests.

Do not mark a profile or sanitizer as passed until the executable has been built and run on the target Windows toolchain. No GitHub Actions workflow is created, modified, or invoked by these instructions.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
