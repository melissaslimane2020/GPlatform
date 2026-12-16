# Command Scheduling

**System 105 — sole authoritative module.**

This module is the single owner of timed command scheduling, its public API, lifecycle controls, documentation, and regression tests.

## Capabilities

- Schedule commands at monotonic deadlines, wall-clock dates, or relative delays.
- Repeat commands at a configured interval without unbounded catch-up bursts.
- Pause and resume while preserving remaining delay.
- Cancel one command or all commands; cancellation during execution takes effect after the callback returns.
- Reschedule pending or paused commands.
- Inspect individual and complete scheduler snapshots, execution counts, outcomes, and diagnostics.
- Dispatch scene commands through SceneCommandProcessor on the caller/owner thread.
- Prune terminal jobs and report callback/command failures.

## Ownership and integration

The scheduler implementation and public header live only in this directory. EditorUI consumes this module's public API; it does not own a second scheduler implementation. Scene-bound jobs are cancelled on scene identity/world changes and editor shutdown.

Scheduling is in-memory: queued jobs are not restored after process restart. Scene references captured by callbacks must remain valid until execution or cancellation.

## Build and tests

GPlatformCommandScheduling exports the module include directory and C++20 requirement. GPlatformCommandSchedulingTests covers deadlines, delayed execution, pause/resume, rescheduling, repeating work, cancellation, scene command dispatch, failure reporting, and pruning.
