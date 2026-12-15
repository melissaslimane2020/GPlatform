# Implementation status
This document distinguishes implemented behavior from known limits. A feature is not considered production-validated merely because its source and tests exist.
## Implemented source behavior
- **Memory:** aligned heap allocator, fixed-size pool allocator with double-free/foreign-pointer checks, linear arena, thread-safe tracking allocator, hard-budget allocator with concurrent byte reservations and peak/live accounting, a PMR adapter for standard containers, and GuardedAllocator with aligned prefix/suffix canaries, freed-memory fill, delayed-free quarantine, invalid/double-free accounting, and live/quarantine validation. Allocator wrappers reclaim outstanding allocations during destruction; upstream allocators must outlive wrappers and clients must destroy objects before bulk reclamation.
- **Tasks:** DAG validation (unknown dependencies and cycles), dependency gating, priority ordering among each ready frontier, retries, per-task elapsed deadline detection, and structured outcomes.
- **Async events:** bounded single-consumer queue with reject, blocking-with-timeout, and drop-oldest backpressure policies; stop drains accepted work.
- **Plugins:** in-process registry and OS dynamic-library loader (Windows LoadLibrary, POSIX dlopen); factory/destroy ABI; dependency presence checks and unload protection for required plugins.
- **Configuration:** deterministic key/value serialization, typed retrieval, layered precedence, user-layer persistence through IFileSystem, and polling file-change watcher.
- **Serialization:** bounded binary primitives/strings, schema registration, sequential version migrations, and versioned archive envelope with signature and payload-size validation.
- **Diagnostics:** scoped CPU timing aggregates, thread-safe counters/gauges, Chrome Trace Event JSON export, replaceable logger sink, and std::terminate report file.
- **Platform:** native filesystem adapter, OS identification, hardware concurrency, environment lookup, executable path on Windows/Linux/macOS; dynamic library abstraction on Windows/POSIX.
- **Build/distribution:** standalone C++20 static library, Engine::Engine target, CMake install/export package config, minimal example.
- **Tests authored:** unit, runtime integration, dynamic plugin load, concurrency, stress, and failure-recovery executables.
## Explicit limitations
- Task deadlines are detected after a task returns; running C++ callables are not forcibly interrupted. Callables needing cancellation must use TaskScheduler cooperative tokens.
- Task priorities are applied when scheduling a ready DAG frontier; this is not a global preemptive scheduler. Retry policy is immediate and has no backoff/jitter.
- Async event queue has one consumer thread; callbacks that block delay the queue. It is not a multi-topic pub/sub broker and does not persist events.
- Dynamic plugins are trusted native code in the host process. There is no sandbox, signature verification, ABI negotiation, automatic dependency discovery, or hot reload. Dependencies must already be loaded.
- Configuration watcher polls file timestamps; it does not guarantee detection of every filesystem event. Layer precedence is insertion order and persistence saves the last layer.
- Schema migrations are caller-supplied byte transformations; field reflection, declarative schemas, and automatic object serialization are not provided.
- CrashReporter handles std::terminate; it is not a signal/SEH handler, minidump generator, or guaranteed async-signal-safe crash dump.
- No ABI stability promise or allocator diagnostics UI, scheduler fairness guarantees, event replay, or cross-process IPC. PoolAllocator supports alignments up to max_align_t only; use HeapAllocator for over-aligned allocations. BudgetAllocator limits requested payload bytes, not allocator metadata or process resident memory. LinearArena reset invalidates all outstanding pointers and does not run object destructors. GuardedAllocator detects guard damage on validate/deallocate and writes to freed payloads while quarantined; it is diagnostic hardening, not a hardware memory-protection boundary, and cannot reliably detect writes after quarantine eviction.
## Validation status
Source-level tests are present in the repository. This session did not execute CMake configure/build, CTest, sanitizers, or Windows/macOS builds. Do not interpret the presence of test targets as a passing test report.

## Lock-free data structures
- **Implemented source:** `Engine::LockFreeMpmcQueue<T>`, a bounded multi-producer/multi-consumer ring queue using per-cell sequence counters and acquire/release publication. Enqueue/dequeue do not wait; false indicates full/empty. Capacity must be a power of two and at least two. Destruction drains queued objects.
- **Contract:** T must be nothrow move-constructible, move-assignable, and destructible. `is_lock_free()` reports whether the target's index and sequence atomics are lock-free; C++ does not guarantee lock-free `size_t` atomics on every platform. The queue is fixed-capacity and not wait-free.
- **Safety limits:** the queue must outlive all concurrent operations; concurrent destruction is unsupported. Failed operations do not distinguish full/empty from contention. No blocking wait, cancellation, persistence, or dynamic resizing.
- **Tests authored:** unit, MPMC exactly-once concurrency, FIFO stress, and destruction/recovery tests are registered in CTest. They are not reported as passing until actually built and run on target platforms.

## Advanced thread scheduling
- **Implemented source:** ThreadPool now has one owner-local deque per worker, a shared submission injector for external producers, owner-local submission for nested tasks, and peer stealing when a worker is idle. Workers prioritize High/Normal/Background work and apply bounded priority aging (one level per 250 ms, capped at High) to reduce starvation. The pool exposes submitted/completed/stolen/queued/active counters and drains accepted work during shutdown.
- **Concurrency contract:** submissions are serialized against shutdown; accepted tasks are drained before workers exit. Task bodies execute outside queue locks. Exceptions are retained by std::packaged_task futures; worker loops survive task failures. Nested tasks may be stolen by other workers.
- **Limits:** queue operations use mutexes; this is not a lock-free scheduler. Priority aging is best-effort, not a hard real-time deadline or preemption guarantee. A running task cannot be forcibly interrupted. No CPU affinity, NUMA placement, per-core quotas, deadline scheduling, or cgroup-aware worker sizing is implemented. The default worker count still uses hardware_concurrency (with a minimum of one), which may overestimate container CPU quota. Calling shutdown from one of the pool's own worker tasks is unsupported.
- **Validation authored:** dedicated unit, TaskScheduler integration, nested-work stealing concurrency, mixed-priority stress/CSV measurement, and exception-recovery tests are registered in CTest. Source presence is not a passing result; no platform build, sanitizer run, or performance sample is claimed until executed.
