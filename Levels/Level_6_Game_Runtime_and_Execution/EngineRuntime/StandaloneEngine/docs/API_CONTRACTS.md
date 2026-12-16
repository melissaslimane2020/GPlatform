# API Contracts
- Fallible operations use Result<T>; value() is valid only on success and error() only on failure.
- LinearArena returns null for zero-size, invalid alignment, and exhaustion. Arena-created object destruction remains the caller's responsibility.
- HeapAllocator requires deallocation with the same alignment. TrackingAllocator records the actual size/alignment and ignores unknown/double deallocation requests.
- PoolAllocator serves fixed-size blocks up to max_align_t alignment and ignores foreign pointers and duplicate frees.
- ThreadPool drains queued work on shutdown. submit() after shutdown throws std::runtime_error.
- TaskGraph rejects missing dependencies and cycles. Priority is descending within ready frontiers. Retry count means retries after the initial attempt. Timeout is an elapsed deadline checked around callable execution; it cannot preempt a running function.
- AsyncEventQueue must be started before post(). Reject returns false at capacity; Block waits up to its timeout; DropOldest evicts the oldest queued event. stop() drains queued callbacks and should be called from a thread other than the consumer callback.
- EventBus snapshots callbacks under lock and invokes outside the lock.
- Plugin dependencies must already be loaded. A plugin cannot be unloaded while another loaded plugin declares it as a dependency. Dynamic libraries export EngineCreatePlugin and EngineDestroyPlugin.
- LayeredConfig searches most recently pushed layer first. save_user persists the last layer only. ConfigWatcher callback runs on its watcher thread.
- BinaryReader bounds-checks reads. SchemaRegistry requires every migration step between the stored and current schema version.
- EngineRuntime lifecycle and tick are owner-thread operations and are not internally synchronized.


- Engine source/API compatibility uses `EngineApiVersionRange` as a half-open interval: minimum inclusive, maximum exclusive. The provider version must share the range's major version and fall inside the interval. This check is not a binary ABI guarantee; dynamically loaded plugins must continue to pass the separate `PluginAbiDescriptor` validation.
