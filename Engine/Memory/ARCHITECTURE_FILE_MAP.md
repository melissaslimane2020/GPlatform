# File map

| Layer | Files | Responsibility |
|---|---|---|
| Build | CMakeLists.txt, cmake/* | Static target and installable CMake package |
| Core | include/Engine/Memory/MemoryTypes.hpp, MemoryConfig.hpp, MemoryErrors.hpp | Shared contracts |
| Allocation | Engine/include/Engine/Memory/Allocator.hpp, Engine/src/Memory/Allocator.cpp | Heap, tracking, budget, governed, guarded and pool allocators |
| Manager | Engine/include/Engine/Memory/MemoryManager.hpp, Engine/src/Memory/MemoryManager.cpp | Category quotas and pools |
| Arena | include/Engine/Memory/Arena/* and existing LinearArena | Stack, scoped, frame, double-buffered, and thread-confined temporary allocation |
| Ownership | include/Engine/Memory/Ownership/ResourceHandle.hpp, ResourceRef.hpp | Generation-safe handles, strong/weak references, and RAII leases |
| Resources | include/Engine/Memory/Resources/ResourceManager.hpp | Thread-safe typed registry, generation validation, and lifetime pins/leases |
| Integration | Engine/CMakeLists.txt | Engine links the separately compiled target |
