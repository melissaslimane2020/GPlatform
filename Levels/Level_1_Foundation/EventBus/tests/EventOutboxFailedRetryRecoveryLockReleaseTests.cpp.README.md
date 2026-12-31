# EventOutboxFailedRetryRecoveryLockReleaseTests

## Purpose

Verify that EventOutbox releases the EventJournal process-level ownership
lease when recovery fails while decoding an OutboxRetry record.

## Scenario

1. Create a valid pending outbox event and close the outbox.
2. Append a journal-framed OutboxRetry record with a malformed payload.
3. Confirm that constructing EventOutbox rejects the corrupt retry state.
4. Remove the damaged journal and reopen the same path.
5. Confirm that reopening succeeds and the empty outbox is usable.

## Invariants

- Invalid retry-state payloads fail closed during recovery.
- Constructor failure does not leave a stale process lock.
- A subsequent owner can acquire the same journal path.

## Execution

Registered as GPlatform.Events.EventOutboxFailedRetryRecoveryLockReleaseTests
in the EventBus CMake test suite.
