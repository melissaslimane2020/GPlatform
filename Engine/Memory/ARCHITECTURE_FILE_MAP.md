# File map

| Layer | Files | Responsibility |
|---|---|---|
| Build | CMakeLists.txt, cmake/* | Static target and installable CMake package |
| Core | include/Engine/Memory/MemoryTypes.hpp, MemoryConfig.hpp, MemoryErrors.hpp | Shared contracts |
| Allocation | Engine/include/Engine/Memory/Allocator.hpp, Engine/src/Memory/Allocator.cpp | Heap, tracking, budget, governed, guarded and pool allocators |
| Manager | Engine/include/Engine/Memory/MemoryManager.hpp, Engine/src/Memory/MemoryManager.cpp | Category quotas and pools |
| Arena | include/.../Arena/* and existing LinearArena | Bounded temporary allocation |
| Ownership | include/.../Ownership/ResourceHandle.hpp | Generation-safe typed handles |
| Resources | include/.../Resources/ResourceManager.hpp | Thread-safe registry and lifetime pins |
| Integration | Engine/CMakeLists.txt | Engine links the separately compiled target |
