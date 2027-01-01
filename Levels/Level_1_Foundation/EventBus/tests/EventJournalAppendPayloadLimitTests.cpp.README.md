# EventJournalAppendPayloadLimitTests

## Purpose

Verifies the append-time enforcement of `EventJournal::MaxRecordPayloadBytes`.
This is distinct from rewrite-time validation and from replay's rejection of
malformed on-disk payload lengths.

## Scenarios

1. Create a journal and commit a small baseline record.
2. Attempt to append a payload exactly one byte larger than the configured
   maximum record payload.
3. Verify the operation returns `NotCommitted`, preserves the caller's
   sequence output parameter, leaves the sequence watermark unchanged, and
   does not modify the journal bytes.
4. Append a valid record immediately afterward and verify that it receives
   the next contiguous sequence.
5. Reopen and replay the journal to verify that only the two valid records
   are present with their original types and payloads.

## Test boundary

The oversized payload is constructed in memory to exercise the public append
validation path. The test does not attempt a maximum-sized successful append;
it specifically verifies that the one-byte-over-limit input is rejected
before file mutation.

## Build and execution

The test is registered as `GPlatform.Events.EventJournalAppendPayloadLimitTests`
when `GPLATFORM_EVENTS_BUILD_TESTS=ON`. It links against
`GPlatform::Events` and uses the repository's standard C++20 test settings.

Run it through the EventBus CTest build configured by the developer. This
document does not claim that the test has been compiled or executed.
