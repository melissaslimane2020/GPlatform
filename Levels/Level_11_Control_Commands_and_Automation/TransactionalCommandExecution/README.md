# Transactional Command Execution (System 103)

This directory is the sole authoritative home of GPlatform's transactional command execution implementation, public contract, documentation, and transaction-specific tests.

## Ownership

- Public header: `include/GPlatform/Scene/SceneCommandExecutionTransaction.hpp`
- Tests: `tests/TransactionalCommandExecutionTests.cpp`
- Documentation: `docs/TRANSACTIONAL_COMMAND_EXECUTION.md`
- CMake target: `GPlatformTransactionalCommandExecution`

The public header retains the existing `GPlatform::Scene::SceneCommandExecutionTransaction` API. Command processors may create a transaction, register created entities, and commit only after the complete batch succeeds. An uncommitted transaction rolls back automatically when its scope exits.

## Transaction contract

1. Capture the original target entity name, Transform component presence/value, and scene dirty flag.
2. Register each entity created by the command batch immediately after creation.
3. Commit explicitly after all validated commands complete.
4. On failure or scope exit without commit, destroy created entities in reverse order and restore the captured target state and dirty flag.
5. Rollback is idempotent and `noexcept`; cleanup failures are contained so they do not replace the original execution failure.

## Boundary and limitations

The current implementation is an owner-thread scene mutation transaction for the operations supported by the Scene command processor. It is not a cross-thread locking primitive or a durable database transaction. Notifications already delivered to observers cannot be withdrawn; rollback emits compensating notifications and the final committed World state remains authoritative. Rollback is best-effort for cleanup operations that themselves fail and must not be described as a universal reversal of external side effects.

Preflight parsing, dependency ordering, authorization, target resolution, and semantic validation are performed by their owning command systems before mutation. This module owns the transaction boundary and recovery of the scene state it explicitly captures; it does not duplicate those systems.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
