# Phase 6 — Packaging, Integration and Security Audit

**Repository:** `melissaslimane2020/GPlatform`  
**Baseline:** `main` at `b777a67b7f020c079d630942519a852150ffd936`  
**Scope:** install/export contracts, external consumers, existing failure-recovery and security test registration.

## Findings from source inspection

### Engine package public-header closure — defect found and repaired

`Engine::Engine` publishes build-interface include roots from both `StandaloneEngine/include` and module-owned include roots in `RuntimePluginArchitecture/StandaloneEngine/include` and `LoggingDiagnostics/Engine/include`. The umbrella header `Engine/Engine.hpp` includes `Engine/Plugins/*` and `Engine/Diagnostics/*` headers from those two external roots. Before this change, the Engine install rule installed only `StandaloneEngine/include/`; therefore a downstream project resolving the installed `Engine::Engine` target could still fail to compile because those public headers were absent from the install prefix.

The Engine install rules now also install:

- `RuntimePluginArchitecture/StandaloneEngine/include/Engine/Plugins/` into `include/Engine/Plugins/`.
- `LoggingDiagnostics/Engine/include/Engine/Diagnostics/` into `include/Engine/Diagnostics/`.

### Installed external consumer — executable validation added

The existing `tests/Packaging/ConsumerSmoke` project already used `find_package(Engine 0.2 CONFIG REQUIRED)` and linked only `Engine::Engine`, but it was not connected to an install-prefix runner. A new CTest case, `engine_installed_package_consumer`, now invokes `tests/Packaging/RunInstalledConsumer.cmake`. The runner installs the full build into a clean prefix, configures the independent consumer against that prefix, builds it, and runs its CTest suite. It forwards generator/platform/toolset/toolchain/configuration settings.

This is a real test implementation and registration. It has **not** been executed in this environment; registration does not prove a passing install or consumer build.

## Existing package/export mechanisms inspected

- Configuration exports `GPlatform::Configuration`, its config/version files, `Threads` dependency metadata, and an install-prefix consumer that checks a compatible exact version and rejects a different major version.
- FoundationSDK exports its Level 1 target closure, installs public headers from the owning Foundation modules, and already has an external install-consumer test that configures, builds, and executes a separate program.
- MemoryResources exports `EngineMemory::EngineMemory`, installs its component and package metadata, and its external consumer runner checks that an out-of-scope Scene lifecycle header is not leaked into the standalone package.
- Audio exports a relocatable `GPlatform::Audio` package and has desktop/Android generator-matrix and installed-consumer checks under the relevant audio test options.
- Engine exports `Engine::Engine`; its config resolves Threads, EngineMemory, GPlatformDiagnostics, and Configuration where enabled.

These are source-level findings. No claim is made that every platform package has been installed successfully.

## Failure recovery and security coverage inspected

The repository contains and CMake-registers dedicated recovery/security suites in several modules, including Configuration secret/authentication/audit/backup tests, EventBus failure-recovery and security tests, MemoryResources failure-recovery and security tests, JobSystem failure-recovery, and StandaloneEngine crash-recovery/runtime-security/plugin-security suites. The Engine CMake registers mode-specific recovery/security cases for runtime subsystems and plugins.

The presence and registration of these tests do not establish that their assertions are complete, that all threat models are covered, or that any test passed. A separate review of each implementation and adversarial test body remains necessary before making security assurance claims.

## Execution status and remaining release gates

- CMake configure: not run.
- Build/install: not run.
- Installed external consumer: registered but not run.
- Failure-recovery tests: source registration inspected; not run.
- Security tests: source registration inspected; not run.
- Windows/MSVC, Android NDK, and audio-only profiles: require separate configure/build/install/consumer evidence.
- GitHub Actions/Workflows: not triggered.

Phase 6 is **partially implemented, not closed**. Closeout requires successful configure/build/CTest evidence for each supported profile, including the new installed Engine consumer, plus targeted review and execution of the recovery/security suites.
