# System Scheduler — System 24

## Authority

This directory is the **only authoritative home** of GPlatform's System Scheduler. Its public contract, implementation, module build definition, tests, and documentation live here. No second System Scheduler implementation is maintained elsewhere in the repository.

## Responsibility

The scheduler registers world-update systems, assigns each a numeric priority, and executes enabled systems during a world update. Lower numeric priorities execute first. Systems with equal priority retain their registration order.

## Public API

- `RegisterSystem(name, priority, update)`: validates and registers a uniquely named callback; returns a stable token.
- `UnregisterSystem(token)`: removes a registered system.
- `SetEnabled(token, enabled)`: enables or disables a registered system.
- `Update(world, deltaSeconds)`: runs enabled systems in deterministic priority order.
- `Update(world, deltaSeconds, input)`: exposes a read-only input context to systems during that update.
- `GetInputSystem()`, `SystemCount()`, and `IsUpdating()`: query the active update context and scheduler state.
- `SetExecutionObserver(observer)`: reports per-system elapsed time and success/failure without allowing observer exceptions to interrupt the update.

## Execution contract

- Lower integer priority runs first; ties preserve registration order.
- Registration names must be non-empty and unique; callbacks must be valid.
- Registration, removal, enabling/disabling, and observer replacement are rejected while an update is executing.
- Recursive updates are rejected.
- Negative, NaN, and otherwise non-comparable delta times are rejected.
- A system exception is reported to the observer and then propagated; later systems are not run in that update.
- The input context is scoped to the input-aware update and is cleared even when a system throws.
- The scheduler is deterministic and single-threaded; it does not create worker threads.

## Layout

- `include/GPlatform/Scene/SystemScheduler.hpp`: the complete header-only implementation and public API.
- `tests/SystemSchedulerTests.cpp`: priority, stable-order, enable/disable, removal, observer, and update-guard coverage.
- `CMakeLists.txt`: standalone module target and optional CTest registration.

## Ownership boundary

The System Scheduler owns only system registration and update ordering. ECS World remains owned by `ECSWorld/`; scene lifecycle remains owned by `SceneManager/`; generic worker/job scheduling remains owned by Level 1 JobSystem. Those systems may consume this scheduler's API, but must not duplicate its implementation.

## Build

The module exposes the `GPlatformSystemScheduler` CMake interface target. It can be included by a parent build with `add_subdirectory(.../SystemScheduler)`. Set `BUILD_TESTING=ON` to register the module's focused test executable.
