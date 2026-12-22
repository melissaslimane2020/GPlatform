# FoundationSDK

GPlatform::FoundationSDK is the supported public Level 1 SDK target and the installed CMake package GPlatformFoundationSDK. It exports the Level 1 public dependency closure rather than a source-tree-only aggregation.

## External consumption

After installing GPlatform, configure an independent consumer project:

    find_package(GPlatformFoundationSDK 1 CONFIG REQUIRED)
    add_executable(my_tool main.cpp)
    target_link_libraries(my_tool PRIVATE GPlatform::FoundationSDK)

The package installs public headers, static libraries, namespaced imported targets, package configuration and same-major version metadata. Its config resolves Threads and OpenSSL Crypto before loading the exported target graph. The SDK aggregates FoundationContracts, JobSystem, EventBus, MemoryResources, Configuration, Diagnostics, TracingProfiling, DependencyGraphCore, Subsystems, FoundationComposition, FoundationSecurity, FoundationHealth and CoreEngineRuntime.

## Relocation and verification

Exported targets use install-relative include paths and the config file resolves external dependencies without referring to the source or build tree. GPlatform.FoundationSDK.InstallConsume installs the configured project into a temporary prefix, configures a separate consumer using only that prefix, builds it, and runs it. This test is opt-in through GPLATFORM_BUILD_TESTS; it is not a claim that it has already been run.

The supported platform/toolchain matrix remains governed by the underlying Foundation modules. Packaging does not imply that unsupported operating systems have gained missing platform backends.
