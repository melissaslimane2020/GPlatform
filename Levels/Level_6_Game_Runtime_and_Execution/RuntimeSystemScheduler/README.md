# Runtime System Scheduler — System 53

## Sole authority

This directory is the single authoritative home of the Runtime System Scheduler (System 53). Its scheduler implementation, core gameplay-system registration, focused tests, module build integration, and ownership documentation live here. No second scheduler implementation is maintained elsewhere in the repository.

## Responsibility

The scheduler registers gameplay/world-update systems and executes enabled systems in deterministic priority order during fixed simulation ticks. Lower numeric priorities execute first; equal priorities retain registration order. The module also owns the built-in transform, movement, and camera systems and their registration with the runtime scheduler.

## Public contract

- Register systems by unique name, integer priority, and update callback.
- Unregister systems and enable/disable them through stable tokens.
- Execute enabled systems against the active runtime World and fixed delta time.
- Provide the current gameplay input context to systems during an update.
- Reject recursive updates and mutations while an update is executing.
- Report per-system elapsed time and success/failure through an observer.
- Register the core transform, movement, and camera gameplay systems.

## Execution guarantees

- Stable ascending priority order; registration order breaks ties.
- Invalid names, empty callbacks, duplicate names, invalid delta times, and token exhaustion are rejected.
- Scheduler state is restored after callback failures; observer failures do not interrupt execution.
- A system failure is reported and propagated; later systems are not run in that update.
- The scheduler is deterministic and single-threaded. Parallel worker/job scheduling remains owned by Level 1.
- The fixed-timestep loop bounds catch-up work and invokes presentation separately from simulation.

## Ownership boundary

The scheduler owns gameplay-system registration and update ordering. Level 3 continues to own the World and scene data structures; Level 1 continues to own generic jobs, events, and worker scheduling. Level 6 owns when and in what priority order gameplay systems execute during play.

## Layout

- `include/GPlatform/Scene/SystemScheduler.hpp`: scheduler API and implementation.
- `include/GPlatform/Runtime/GameplaySystems.hpp`: core transform, movement, and camera systems plus their registration.
- `tests/SystemSchedulerTests.cpp`: focused priority, stable-order, enable/disable, removal, observer, and update-guard tests.
- `CMakeLists.txt`: runtime target integration and optional focused CTest target.

## Build

The root build adds this module after `GPlatformRuntime` is created. With `GPLATFORM_BUILD_TESTS=ON`, the focused test target is registered as `GPlatform.RuntimeSystemScheduler`.

## Verification status

This migration updates source ownership and build registration. No build or test execution is claimed as part of the migration.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
