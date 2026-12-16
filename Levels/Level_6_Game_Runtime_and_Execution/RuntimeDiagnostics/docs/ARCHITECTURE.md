# Diagnostics architecture
The Diagnostics target is a separately linkable C++20 library. Its dependency direction is one-way: host subsystems call the instrumentation adapters and public services; Diagnostics does not include subsystem implementation headers. Logger has a bounded queue and worker. Metrics and registries are independently usable. Tracing stores completed spans in memory. Profiling is CPU wall-clock scope timing. Health callbacks run outside registry locks. CrashReporter writes textual metadata and uses DbgHelp for native Windows minidumps; other platforms report binary dumps unsupported.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
