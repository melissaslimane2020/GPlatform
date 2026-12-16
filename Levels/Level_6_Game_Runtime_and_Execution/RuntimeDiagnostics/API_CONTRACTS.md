# API contracts
- Start Logger before submitting records. The queue is bounded; overflow increments dropped or blocks according to config. Stop drains accepted records and joins the worker.
- Sinks are invoked serially on the logger worker. A sink must not call Flush on the same logger from its Write callback.
- Redaction is best-effort pattern scrubbing, not a complete secret detector. Never log credentials or sensitive payloads.
- Metric names should be bounded; do not encode user IDs or unbounded labels into metric names.
- EndSpan records a completed span. Unfinished spans are omitted from Chrome Trace export.
- Health checks are copied under lock and executed without holding the registry mutex.
- On Windows, MinidumpWriter uses DbgHelp MiniDumpWriteDump and CrashReporter writes a companion .dmp file. Other platforms return Unsupported for binary dumps while preserving the textual report.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
