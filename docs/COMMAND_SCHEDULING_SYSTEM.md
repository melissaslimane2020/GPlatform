# Command Scheduling System

`SceneCommandScheduler` dispatches scene commands when a monotonic deadline is reached. It is a runtime scheduler, not a second command parser: every due scene command is executed by `SceneCommandProcessor::Apply`, so existing target resolution, validation, dependency ordering, transaction rollback, and durable command-history recording remain in effect.

## Runtime integration

`EditorPanels` owns the scheduler and exposes:

- `ScheduleSceneCommandAt(timePoint, instructions, scene)`: queue a one-shot command for a `steady_clock` deadline.
- `ScheduleSceneCommandAtWallClock(systemTime, instructions, scene)`: queue against an absolute system-clock date/time; it is converted to a monotonic deadline when scheduled.
- `ScheduleSceneCommandAfter(delay, instructions, scene)`: queue a one-shot command after a relative delay.
- `PumpScheduledCommands(activeScene)`: dispatch due jobs on the editor's frame/timer thread.
- The Win32 editor frame timer calls `PumpScheduledCommands` automatically. Callbacks therefore mutate the scene on the editor/scene owner thread rather than on a timer worker thread.

The selected entity ID is captured when the job is scheduled. A scene switch cancels all jobs bound to the previous scene before another pump can invoke them. Editor shutdown also cancels queued jobs.

## Scheduler controls and semantics

The scheduler supports absolute and relative deadlines, optional repeat intervals, pause/resume with remaining-delay preservation, rescheduling, cancellation, status snapshots, terminal-job pruning, and bulk cancellation. A repeating job runs at most once per pump; missed intervals are skipped to avoid a catch-up burst. Rejected commands and callback exceptions become `Failed` jobs with a diagnostic. Cancellation requested while a callback is executing takes effect when that callback returns.

`Pump` is deterministic when supplied an explicit time point, which allows deadline, pause, repeat, and cancellation behavior to be tested without sleeping.

## Lifetime and persistence

Scheduled callbacks are held in memory and are not restored after process restart. A scene passed to `ScheduleSceneCommandAt/After` must remain alive until its job is executed or cancelled. The editor integration enforces this by cancelling scene-bound jobs when the active scene changes and during shutdown. Command execution results continue to be recorded by the existing durable `CommandHistoryStore`; schedule definitions themselves are not persisted.

## Verification

`tests/Core/CommandSchedulingTests.cpp` covers deadline enforcement, exactly-once execution, pause/resume, repeat cadence and missed-interval handling, cancellation, failure reporting, pruning, and a real scheduled `create entity` command dispatched through `SceneCommandProcessor`. The test is registered as `GPlatform.CommandScheduling` when `GPLATFORM_BUILD_TESTS=ON`.

The test has been added but has not been executed in this environment. No Windows build or runtime validation is claimed.
