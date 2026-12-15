# Failure recovery
Queue overflow is observable through dropped statistics. Sink errors increment writeErrors. Flush propagates sink flush failures. File sinks return I/O errors rather than silently reporting success. Crash reporting is best effort and is not async-signal-safe; it must not be treated as a hard-crash signal handler.
