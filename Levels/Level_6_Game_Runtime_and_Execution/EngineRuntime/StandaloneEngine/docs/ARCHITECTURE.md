# Architecture
Engine is a standalone C++20 library. Public contracts are under include/Engine; implementation is under src. Runtime composes generic subsystems and does not know about rendering, physics, audio, scenes, or other application domains.
## Dependency policy
The engine uses the C++ standard library, OS dynamic-library APIs, and the platform thread implementation. No third-party package is required. Application-specific systems depend on Engine contracts; Engine must never depend on them.
## Runtime flow
EngineRuntime owns the registered subsystem lifecycles and worker pool. Subsystems initialize in registration order, update on the owner thread, and shut down in reverse successful-initialization order. Initialization failure rolls back only subsystems that completed initialization.
## Major services
MemoryManager composes a tracked heap allocator and named fixed-size pools; LinearArena remains available for frame/scope allocations. TaskGraph schedules dependency frontiers on ThreadPool. AsyncEventQueue isolates event producers from one consumer with an explicit overflow policy. PluginManager owns both plugin instances and their dynamic-library handles. LayeredConfig resolves values from highest to lowest precedence. SchemaRegistry applies sequential version migrations before decoded payloads reach callers.
## Diagnostics and safety boundaries
Profiling, tracing and metrics are opt-in services. CrashReporter only observes C++ termination. Native plugins are trusted code and must be built against a compatible compiler/runtime/ABI.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
