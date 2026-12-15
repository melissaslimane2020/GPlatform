# Architecture
Engine is a standalone C++20 library. Public contracts are under include/Engine; implementation is under src. Runtime composes generic subsystems and does not know about rendering, physics, audio, scenes, or other application domains.
## Dependency policy
The engine uses the C++ standard library and the platform thread implementation provided by the toolchain. No third-party package is required. Application-specific systems depend on Engine contracts; Engine must never depend on them.
## Modules currently implemented
Core Result/Error, Memory LinearArena, Threading ThreadPool, Tasks cooperative-cancellation scheduler, Events typed synchronous bus, Time monotonic clock/fixed step, Diagnostics logger sink, Configuration key/value parser, Serialization bounded binary primitives, Platform native filesystem interface/adapter, Plugins in-process lifecycle registry, Runtime subsystem lifecycle and rollback.
