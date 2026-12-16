# Transactional Command Execution

`SceneCommandProcessor::Apply` executes a parsed command batch inside
`SceneCommandExecutionTransaction`.

## Preflight

Parsing, dependency ordering, and semantic validation complete before the
transaction begins. A parse error, dependency cycle, invalid target, or invalid
parameter rejects the whole batch without changing the scene.

## Transaction boundary

The current command language mutates one active target and can create entities.
The transaction therefore captures:

- The original target entity name and whether it had a Transform component.
- The complete original Transform value when present.
- The scene dirty flag.
- Every entity created by the command batch, in creation order.

Commands run in validated dependency order. Entity creation is registered with
the transaction immediately. A successful batch calls `Commit()`; the RAII
guard otherwise rolls back during exception unwinding. Execution invariant
failures (including failed UTF-8 conversion, a missing target, or a missing
Transform) are treated as transaction failures, not as per-command skips.

## Rollback

Rollback destroys newly created entities in reverse order, restores the
original target name and Transform/component presence, and restores the prior
scene dirty flag. Rollback is idempotent and `noexcept`; cleanup failures are
contained so they cannot replace the original execution failure. The command
report returns zero applied commands and a rollback diagnostic after failure.

World change/event notifications already emitted by an operation cannot be
withdrawn. Rollback emits compensating destruction/restoration notifications;
listeners must treat the final committed World state as authoritative. The
transaction is an owner-thread scene mutation boundary, not a cross-thread
locking primitive or a durable database transaction.

## Tests

`GPlatformSceneCommandParserTests` also exercises explicit rollback of a
renamed/transformed target and a newly created entity, verifies dirty-state
restoration, and verifies that committed changes survive transaction teardown.
Build and run the focused test with the supported Windows/MSVC toolchain.
No build or runtime result is claimed until that toolchain actually runs it.
