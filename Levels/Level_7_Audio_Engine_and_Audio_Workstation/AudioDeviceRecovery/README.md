# System 66 — Audio Device Recovery

This directory is the sole authoritative owner of audio-device loss detection,
recovery retry policy, recovery telemetry, and application/system interruption
reason contracts for GPlatform.

## Responsibilities
- Monitor native output-device state without running recovery work on the real-time audio callback.
- Detect unexpected stopped devices and retry backend start.
- Apply bounded exponential retry backoff (250 ms to 5 s).
- Expose detection, attempt, success, failure, monitoring, and device-running statistics.
- Own interruption reason validation, reference-counted focus/suspension state, transition rollback on backend failure, and interruption telemetry.
- Stop and join the monitor deterministically during engine shutdown.

## Ownership
All implementation, public declarations, tests, build configuration, and documentation
for System 66 live only in this directory. The audio engine uses this module through
a narrow integration boundary; backend-specific probing and start operations remain
provided by the owning engine because the native device handle belongs to its backend.

## Real-time constraints
The monitor is a control-thread facility. The audio callback must never wait for this
thread, perform device restart, allocate for recovery, or execute blocking I/O.
The interruption controller serializes independent interruption causes and only commits state after a successful backend transition. The supplied probe/recovery callbacks serialize backend access with the engine.
