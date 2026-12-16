# Command History Store

The sole authoritative implementation of GPlatform command-history persistence.

## Ownership

All implementation, public API, persistence documentation, and the independent CMake test target for CommandHistoryStore live in this directory. No second implementation is maintained elsewhere.

## Capabilities

- Append-only durable command records with versioned, length-prefixed `GPH1` frames.
- Stable monotonically increasing record IDs and Unix-millisecond timestamps.
- Persistence of original commands, target IDs, outcomes, parsed/applied/rejected counts, summaries, and diagnostics.
- UTF-8 and Arabic text preservation.
- Read-all, case-insensitive search, explicit clear, and recovery from an incomplete final frame.
- A default per-user data path on Windows with a portable working-directory fallback.

## Build and test

The root project adds this module. When `GPLATFORM_BUILD_TESTS=ON`, the module creates the independent `GPlatformCommandHistoryStoreTests` executable and registers `GPlatform.CommandHistoryStore` with CTest.

The test source is owned by this module and validates append, ordering, reload, Arabic text, diagnostics, search, and clear.

## Integration

Consumers include `GPlatform/Scene/CommandHistoryStore.hpp`; the root build exposes this module's include directory. The implementation remains header-only, with no duplicate source implementation.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
