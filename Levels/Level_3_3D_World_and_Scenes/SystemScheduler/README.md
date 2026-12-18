# World System Scheduler — System 53

## Sole authority

This directory is the single authoritative home of the world-update SystemScheduler (System 53). Its scheduler API and implementation, built-in world-update systems, module build integration, focused tests, and ownership documentation live here. No scheduler implementation, focused scheduler test suite, or parallel authoritative scheduler documentation is maintained under Level 6 or elsewhere in the repository.

## Responsibility

The scheduler registers world-update systems and executes enabled systems in deterministic ascending priority order during simulation updates. Lower numeric priorities execute first; equal priorities retain registration order. The module also contains the built-in transform, movement, and camera systems and their registration with the scheduler.

## Public contract

- Register systems by unique name, integer priority, and update callback.
- Unregister systems and enable/disable them through stable tokens.
- Execute enabled systems against the active scene World and the supplied simulation delta time.
- Provide the current gameplay input context to systems during an update.
- Reject recursive updates and mutations while an update is executing.
- Report per-system elapsed time and success/failure through an observer.
- Register the built-in transform, movement, and camera world-update systems.

## Execution guarantees

- Stable ascending priority order; registration order breaks ties.
- Invalid names, empty callbacks, duplicate names, invalid delta times, and token exhaustion are rejected.
- Scheduler state is restored after callback failures; observer failures do not interrupt execution.
- A system failure is reported and propagated; later systems are not run in that update.
- The scheduler is deterministic and single-threaded. Parallel worker/job scheduling remains owned by Level 1.
- The scheduler does not own the game loop, fixed-step accumulator, catch-up policy, pause/resume lifecycle, or presentation cadence. Level 6 owns those runtime orchestration responsibilities and calls the scheduler at the appropriate simulation boundary.

## Ownership boundary

Level 3 owns world/scene update ordering and the scheduler contract because those responsibilities operate on and coordinate Level 3 World state. Level 6 owns game-session lifecycle and fixed-step loop orchestration; it invokes the Level 3 scheduler and may provide runtime-owned systems through its public registration contract, but it does not own or duplicate the scheduler. Level 1 owns generic jobs, events, and worker scheduling.

## Layout

- `include/GPlatform/Scene/SystemScheduler.hpp`: scheduler API and implementation.
- `include/GPlatform/Runtime/GameplaySystems.hpp`: built-in transform, movement, and camera world-update systems plus their registration.
- `tests/SystemSchedulerTests.cpp`: focused priority, stable-order, enable/disable, removal, observer, and update-guard tests.
- `CMakeLists.txt`: integration with the existing runtime target and optional focused CTest target.

## Build

The root build adds this Level 3 module after `GPlatformRuntime` is created, so the scheduler extends the existing runtime target without creating a second runtime library. With `GPLATFORM_BUILD_TESTS=ON`, the focused target `GPlatformSystemSchedulerTests` is registered as `GPlatform.SystemScheduler`.

## Verification status

The module path, ownership declarations, and CMake/CTest registration are maintained together in this Level 3 directory. Repository changes are not a claim that a local Windows build or test run has occurred; run the configured `GPlatform.SystemScheduler` CTest target in the supported Windows build environment.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 3 may depend on systems in Level 3 and all lower levels (Levels 1 through 2). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
