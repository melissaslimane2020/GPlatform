# World Time Management

`WorldTimeManagement` provides one deterministic simulation clock per managed world.
It is a runtime controller, not a display-only clock.

## Runtime behavior

- Each attached world owns an independent fixed-step accumulator, elapsed simulation time,
  tick counter, interpolation alpha, time scale, pause state, and dropped-time diagnostics.
- `AdvanceWorld` runs zero or more ECS updates using the configured fixed delta. The
  configured catch-up limit bounds work after a long frame.
- Frame deltas above `maxFrameDeltaSeconds` are explicitly reported as dropped time.
  Excess accumulated whole steps after the catch-up limit are also discarded while the
  fractional remainder is retained for interpolation. Dropped and accepted deltas in the
  time-frame result are measured in scaled simulation seconds.
- Time scale is applied before accumulation. A scale of zero freezes simulation without
  changing the world's lifecycle state.
- `SetPaused` coordinates with `MultiWorldManager` lifecycle pause/resume, so paused
  worlds do not execute ECS systems.
- Per-step and per-frame events are published to that world's private EventBus:
  `WorldTimeAdvancedEvent` and `WorldTimeFrameEvent`.
- `AdvanceAll` advances attached worlds in stable ID order and continues after an
  individual world reports an error.

## Integration

Attach a controller to the existing multi-world runtime after creating and starting worlds:

```cpp
GPlatform::Scene::MultiWorldManager worlds;
std::string error;

worlds.CreateWorld("overworld", "Overworld", &error);
worlds.InitializeWorld("overworld", &error);
// Register the world's ECS systems before StartWorld.
worlds.StartWorld("overworld", &error);

GPlatform::Scene::WorldTimeManagement time(worlds);
time.AttachWorld("overworld", {1.0 / 60.0, 0.25, 8}, &error);

// Call once per rendered frame with the measured frame delta.
GPlatform::Scene::WorldTimeAdvanceResult frame;
time.AdvanceWorld("overworld", frameDeltaSeconds, &frame, &error);
// frame.interpolationAlpha can be used by the renderer for visual interpolation.
```

The time controller is the time-scale authority for worlds attached to it; it resets the
legacy `MultiWorldManager` scale to 1.0 on attachment to prevent applying the scale twice.
Worlds not attached to a `WorldTimeManagement` instance retain the existing
`MultiWorldManager::TickWorld/TickAll` behavior.

## Validation

The multi-world integration test target includes coverage for independent clocks, fixed
step counts, per-world time scaling, pause/resume, bounded catch-up, dropped time,
snapshots, reset, and duplicate/invalid configuration handling.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
