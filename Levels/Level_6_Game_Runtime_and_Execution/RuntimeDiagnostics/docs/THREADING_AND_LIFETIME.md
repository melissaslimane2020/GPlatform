# Threading and lifetime
Logger owns one worker thread. Start creates it; Stop requests drain and joins it. Producers synchronize through a mutex and condition variables. Sink writes are serialized by the worker. A sink must not call Flush or Stop on the same Logger from its Write callback. The host must serialize DiagnosticsService shutdown against use of returned logger references. A CrashReporter installed as the process terminate handler must remain alive until it is destroyed; its destructor restores the previously installed terminate handler.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
