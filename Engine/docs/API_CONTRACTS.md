# API Contracts
- Fallible API operations use Result<T>; value() is valid only on success and error() only on failure.
- LinearArena returns null for zero-size, invalid alignment, and exhaustion. Arena-created object destruction remains the caller's responsibility.
- ThreadPool drains queued work on shutdown. submit() after shutdown throws std::runtime_error.
- Task cancellation is cooperative: the callable receives a token and must check it during long work. Cancellation cannot forcibly interrupt a running function.
- EventBus snapshots callbacks while locked and invokes outside the lock.
- NativeFileSystem returns Io errors and creates parent directories on writes.
- BinaryReader bounds-checks primitive and string reads; strings have a configurable maximum size.
- PluginRegistry loads in-process plugin objects; it does not load dynamic libraries.
- EngineRuntime initializes in registration order, rolls back initialized subsystems on failure, ticks in registration order, and shuts down in reverse order.
