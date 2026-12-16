# Failure and recovery
Listener and middleware exceptions are converted to EventResult failures; they do not unwind through the publisher. Queue saturation returns QueueFull in reject mode or blocks the producer in block mode. Shutdown(drain=true) stops accepting new work and drains queued tasks; Shutdown(false) discards pending tasks.

The dead-letter container is bounded and memory-only. It does not persist across process restart. Automatic retry, dead-letter routing and replay authorization remain integration work and must not be described as active guarantees until implemented and tested.
