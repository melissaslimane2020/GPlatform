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

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
