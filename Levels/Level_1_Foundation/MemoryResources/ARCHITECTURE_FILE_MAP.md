# File map

| Layer | Files | Responsibility |
|---|---|---|
| Build | `CMakeLists.txt`, `cmake/*` | Static target, installable package, and Level 1-owned unit test registration |
| Core | `include/Engine/Memory/MemoryTypes.hpp`, `MemoryConfig.hpp`, `MemoryErrors.hpp` | Shared contracts |
| Allocation | `include/Engine/Memory/Allocator.hpp`, `src/Memory/Allocator.cpp` | Heap, tracking, budget, governed, guarded and pool allocators |
| Fixed audio pool | `include/GPlatform/Audio/FixedMemoryPool.hpp` | Header-only, bounded fixed-block allocator used by Audio |
| Manager | `include/Engine/Memory/MemoryManager.hpp`, `src/Memory/MemoryManager.cpp` | Category quotas and pools |
| Arena | `include/Engine/Memory/Arena/*`, `include/Engine/Memory/LinearArena.hpp`, `src/Memory/LinearArena.cpp` | Stack, scoped, frame, double-buffered, thread-confined and linear temporary allocation |
| Ownership | `include/Engine/Memory/Ownership/ResourceHandle.hpp`, `ResourceRef.hpp` | Generation-safe handles, strong/weak references, and RAII leases |
| Resources | `include/Engine/Memory/Resources/ResourceManager.hpp` | Thread-safe typed registry, generation validation, and lifetime pins/leases |
| Scene ownership | `include/GPlatform/Scene/WorldResourceOwnership.hpp` | World-level resource ownership adapter |
| Subsystem integration | `integrations/Subsystems/ResourceSubsystemAdapter.hpp`, `ResourceSubsystemAdapter.cpp` | Registers memory/resource services with the subsystem registry |
| Tests | `Tests/Unit/*`, `Tests/Integration/*`, `Tests/Security/*` | Unit, integration, and safety validation |
| Diagnostics integration | `GPlatform/Diagnostics/integrations/MemoryDiagnosticsAdapter.cpp` | Diagnostics-owned adapter; remains compiled by the Diagnostics target |
