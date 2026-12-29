# FoundationSDK

`GPlatform::FoundationSDK` is the supported public Level 1 SDK target and the installed CMake package `GPlatformFoundationSDK`. It is an aggregation package: it exports only its own interface target and resolves implementation libraries from their owning installed packages. It does not re-export implementation targets or duplicate their install ownership.

## External consumption

After installing GPlatform, configure an independent consumer project:

    find_package(GPlatformFoundationSDK 1 CONFIG REQUIRED)
    add_executable(my_tool main.cpp)
    target_link_libraries(my_tool PRIVATE GPlatform::FoundationSDK)

The package installs the FoundationSDK public headers, namespaced SDK target, package configuration and same-major version metadata. Its config resolves the owning packages before loading the SDK target:

- `GPlatformRuntime`: FoundationContracts, JobSystem, TracingProfiling, FoundationComposition, FoundationSecurity, FoundationHealth and Level 1 CoreEngineRuntime.
- `GPlatformEvents`: EventBus.
- `EngineMemory`: MemoryResources.
- `GPlatformConfiguration`: Configuration.
- `GPlatformDiagnostics`: LoggingDiagnostics.
- `GPlatformSubsystems`: DependencyGraphCore and Subsystems.

Each implementation remains exported by its canonical owner. The SDK target links those imported targets through install-interface names, so downstream consumers do not need source-tree paths.

## Relocation and verification

The installed-package consumer test installs the configured project into a temporary prefix, configures a separate consumer using that prefix, builds it, and runs it. This test is opt-in through `GPLATFORM_BUILD_TESTS`; its presence is not a claim that it has already been run.

The supported platform/toolchain matrix remains governed by the underlying Foundation modules. Packaging does not imply that unsupported operating systems have gained missing platform backends.
