# Installed Engine Consumer Runner

This script is invoked by the `engine_installed_package_consumer` CTest case when `ENGINE_BUILD_TESTS` is enabled.

It installs the current build (including exported Engine dependencies) into a fresh prefix, configures the separate `ConsumerSmoke` project using only that prefix, builds it, and runs its CTest case. The consumer project uses `find_package(Engine 0.2 CONFIG REQUIRED)` and links only `Engine::Engine`.

The test forwards the active generator, generator platform/toolset, toolchain file, and configuration so multi-config and vcpkg-based builds retain their toolchain identity.

A successful run proves this installed consumer path only. It does not replace ABI compatibility, multi-platform, security penetration, or full runtime recovery testing.
