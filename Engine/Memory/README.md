# Engine Memory

EngineMemory is a separately built static library extracted from the Engine target's allocator, arena and manager source files. It exports EngineMemory::EngineMemory. This is an implementation target, not a directory-only facade.

The integrated foundation provides aligned heap allocation, tracking, hard budgets, governor reservations, guard regions and bounded quarantine; category/global budgets and named fixed-block pools; PMR integration; a linear arena; a checked stack arena with marker/rewind scopes; frame and double-buffered arenas; a thread-confined arena suitable for one instance per worker thread; and a typed generation-checked resource registry with strong references, weak references, and explicit RAII leases. Registry lookups return shared lifetime pins, so removing a resource from the registry does not invalidate active users.

Arena reset/rewind invalidates allocations after the boundary and does not invoke placement-new destructors. DoubleBufferedArena does not synchronize with GPU fences: callers must ensure a buffer is no longer in use before it is reused. ThreadLocalArena rejects allocation/reset from any thread other than its construction thread. Allocator adapters retain references: upstream allocators and governors must outlive adapters and their outstanding allocations.
