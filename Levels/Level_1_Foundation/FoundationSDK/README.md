# FoundationSDK

`GPlatform::FoundationSDK` is the supported build-tree aggregation target for Level 1 consumers. It provides C++20 requirements, the Foundation include surface and transitive links to the Level 1 foundation graph plus FoundationHealth.

## Public identity

Include `GPlatform/FoundationSDK/FoundationSDK.hpp` for the SDK name and semantic version constants.

## Consumption

Within the GPlatform CMake build, link a consumer to `GPlatform::FoundationSDK`. The consumer test in `tests/FoundationSDKConsumerTests.cpp` compiles against the SDK umbrella identity, FoundationHealth and Diagnostics metrics.

## Packaging boundary

The aggregate target is currently a build-tree target. Its header is installed, but a relocatable external package export for the entire Level 1 dependency graph is not claimed here: several transitive targets still need a single coherent export/config package. The existing Diagnostics and subsystem package exports remain owned by their respective modules.
