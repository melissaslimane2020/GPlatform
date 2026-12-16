# File map

| Layer | Files | Responsibility |
|---|---|---|
| Build | CMakeLists.txt, cmake/* | Static target and installable CMake package |
| Core | include/Levels/Level_1_Foundation/MemoryResources/MemoryTypes.hpp, MemoryConfig.hpp, MemoryErrors.hpp | Shared contracts |
| Allocation | Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/Allocator.hpp, Levels/Level_1_Foundation/MemoryResources/src/Memory/Allocator.cpp | Heap, tracking, budget, governed, guarded and pool allocators |
| Manager | Levels/Level_1_Foundation/MemoryResources/include/Levels/Level_1_Foundation/MemoryResources/MemoryManager.hpp, Levels/Level_1_Foundation/MemoryResources/src/Memory/MemoryManager.cpp | Category quotas and pools |
| Arena | include/Levels/Level_1_Foundation/MemoryResources/Arena/* and existing LinearArena | Stack, scoped, frame, double-buffered, and thread-confined temporary allocation |
| Ownership | include/Levels/Level_1_Foundation/MemoryResources/Ownership/ResourceHandle.hpp, ResourceRef.hpp | Generation-safe handles, strong/weak references, and RAII leases |
| Resources | include/Levels/Level_1_Foundation/MemoryResources/Resources/ResourceManager.hpp | Thread-safe typed registry, generation validation, and lifetime pins/leases |
| Integration | Engine/CMakeLists.txt | Engine links the separately compiled target |
