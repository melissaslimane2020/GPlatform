# API contracts
- Start Logger before submitting records. The queue is bounded; overflow increments dropped or blocks according to config. Stop drains accepted records and joins the worker.
- Sinks are invoked serially on the logger worker. A sink must not call Flush on the same logger from its Write callback.
- Redaction is best-effort pattern scrubbing, not a complete secret detector. Never log credentials or sensitive payloads.
- Metric names should be bounded; do not encode user IDs or unbounded labels into metric names.
- EndSpan records a completed span. Unfinished spans are omitted from Chrome Trace export.
- Health checks are copied under lock and executed without holding the registry mutex.
- On Windows, MinidumpWriter uses DbgHelp MiniDumpWriteDump and CrashReporter writes a companion .dmp file. Other platforms return Unsupported for binary dumps while preserving the textual report.
