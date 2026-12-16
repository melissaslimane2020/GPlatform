# Transactional Scene Save (System 36)

## Authority

This directory is the single authoritative home of GPlatform's Transactional Scene Save system. It owns transactional scene-file replacement, preservation of the last committed generation, validation of staged and committed files, rollback after failed validation, transaction reports, tests, and dedicated documentation.

No parallel Transactional Scene Save implementation, test suite, or dedicated documentation is maintained elsewhere. SceneManager and AsyncSceneSaver consume this module's public API; they do not own copies of its implementation.

## Layout

- include/GPlatform/Scene/TransactionalSceneStore.hpp: public transaction API and rollback report.
- tests/TransactionalSceneStoreTests.cpp: transaction commit, backup preservation, and failure-preservation tests.
- docs/TRANSACTIONAL_SCENE_SAVE.md: guarantees, boundaries, and integration contract.
- CMakeLists.txt: exported interface target and dedicated test registration.

## Contract

1. Serialize concurrent in-process save transactions.
2. Refuse to overwrite an existing scene that cannot first be read and validated.
3. Stage the previous committed scene beside the destination, validate it, and atomically promote it to the .txn.bak rollback slot.
4. Write the new scene through the scene serializer's atomic replacement path.
5. Read the committed destination back and validate its scene identity before reporting success.
6. If post-write validation fails, restore the verified previous generation and verify the restored file. For a first save, remove an invalid newly-created destination.
7. Return an explicit report describing preservation, commit, rollback, and failure state.

The transaction backup is the immediate previous committed generation. Durable checkpoint history and recovery-point selection remain the responsibility of SceneRecovery/.

## Consumers

- SceneManager delegates synchronous Save and Save As operations to this module.
- AsyncSceneSaver delegates worker-thread snapshot commits to the same module.
- Consumers link GPlatform::TransactionalSceneSave; no consumer duplicates transaction logic.

## Platform boundary

The current implementation uses Win32 file replacement and write-through APIs and is Windows/MSVC-specific.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
