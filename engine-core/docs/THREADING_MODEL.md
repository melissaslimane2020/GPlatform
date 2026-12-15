# Threading Model

Document named thread roles (for example main, render, I/O, and worker) only where the host runtime actually provides them. Every API must state whether it is thread-safe, thread-confined, or externally synchronized.

Jobs must not silently execute on a UI or render thread. Dispatchers must define queue ordering, back-pressure, cancellation, and shutdown behavior. Locks must have an explicit ownership policy and avoid callbacks while holding internal locks.

Validation includes race tests, stress tests, deadlock-sensitive tests, and platform-specific thread-affinity checks.
