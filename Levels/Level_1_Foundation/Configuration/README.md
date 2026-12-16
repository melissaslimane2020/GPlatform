# GPlatform Configuration

Standalone C++20 configuration library. It provides typed values, dotted-path parsing, schema rules, validation, revisioned snapshots, transactional updates, layered resolution, profiles, migration callbacks, watchers, serializer/deserializer, pluggable persistence and recovery.

## Build

```sh
cmake -S . -B build -DGPLATFORM_CONFIGURATION_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The module is deliberately not added to the repository root build: the request was to add this subtree without modifying existing files. Consumers can use `add_subdirectory(GPlatform/Configuration)` from their own integration or install the standalone package.

## Persistence and secrets

The file format is a small deterministic key/value format for scalar settings, not a general JSON implementation. The in-memory store is thread-safe. The atomic writer is available as a low-level storage primitive. Secret protection fails closed on platforms where a native secure-storage adapter has not been integrated; do not treat the generic settings serializer as encrypted storage.

