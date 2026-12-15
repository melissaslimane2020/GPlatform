# Engine Memory

EngineMemory is a separately built static library extracted from the Engine target's allocator, arena and manager source files. It exports EngineMemory::EngineMemory. This is an implementation target, not a directory-only facade.

The integrated foundation provides aligned heap allocation, tracking, hard budgets, governor reservations, guard regions and bounded quarantine; category/global budgets and named fixed-block pools; PMR integration; a linear arena; a checked stack arena with marker/rewind scopes; and a typed generation-checked resource registry. Registry lookups return shared lifetime pins, so removing a resource from the registry does not invalidate active users.

Arena rewind invalidates allocations after the marker and does not invoke placement-new destructors. Allocator adapters retain references: upstream allocators and governors must outlive adapters and their outstanding allocations.
