# RuntimeExecution — Game host facade, frame pipeline and input contract

## Ownership

RuntimeExecution is the Level 6 owner of the GPlatform host-facing GameRuntime facade, the canonical game-frame pipeline and the sole GPlatform InputSystem contract.

## Contract split

- `GameRuntime` loads project/start-scene content and coordinates host-level services. It delegates play-session creation/stopping to GameSessionController and per-frame execution to that controller and FrameExecutionPipeline.
- `FrameExecutionPipeline` is the only owner of GPlatform frame phase order: Input, Update, ParallelTasks, fixed-step Simulation/SystemScheduler, Render, Complete/Failed. It owns frame timing/counters/phase diagnostics, not session lifetime.
- `InputSystem` owns keyboard/mouse/action state and Editor/Game contexts. It translates supported native messages forwarded by the platform host. It does not create windows, pump messages or own sessions.
- Level 1 JobSystem and RuntimeTaskCoordinator provide worker/task execution; FrameExecutionPipeline coordinates their use but does not own their worker lifecycle.
- Level 3 owns Scene, World and SystemScheduler; RuntimeExecution consumes those contracts without redefining them.

## Lifecycle rules

A session must not be stopped or its runtime scene destroyed while FrameExecutionPipeline is executing. GameRuntime's Stop/Shutdown path must delegate session cleanup before releasing host services. Input context is switched by the session coordinator; input device state remains owned by the single InputSystem instance.

No alternate EditorInputSystem, GameInputSystem, GameFrameLoop or duplicate public GameRuntime contract may be added for these responsibilities.
