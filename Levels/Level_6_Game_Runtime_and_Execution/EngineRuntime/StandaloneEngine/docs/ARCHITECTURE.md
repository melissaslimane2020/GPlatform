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
