# File map

| Layer | Files | Responsibility |
|---|---|---|
| Build | `CMakeLists.txt`, `cmake/*` | Static target, installable package, and Level 1-owned unit/integration/safety test registration |
| Core | `include/Engine/Memory/MemoryTypes.hpp`, `MemoryConfig.hpp`, `MemoryErrors.hpp`, `IAllocator.hpp` | Shared contracts and Level 1-owned operation results |
| Allocation | `include/Engine/Memory/IAllocator.hpp`, `Allocator.hpp`, `PmrMemoryResource.hpp`, `src/Memory/Allocator.cpp` | Allocator contract, PMR adapter, heap, tracking, budget, governed, guarded and pool allocators |
| Fixed audio pool | `include/GPlatform/Audio/FixedMemoryPool.hpp` | Header-only, bounded fixed-block allocator used by Audio |
| Manager | `include/Engine/Memory/MemoryManager.hpp`, `src/Memory/MemoryManager.cpp` | Category quotas, manager-owned governed arenas, pools, and pool telemetry |
| Arena | `include/Engine/Memory/Arena/*`, `include/Engine/Memory/LinearArena.hpp`, `src/Memory/LinearArena.cpp` | Stack, scoped, frame, double-buffered, thread-confined and linear temporary allocation |
| Ownership | `include/Engine/Memory/Ownership/ResourceHandle.hpp`, `ResourceRef.hpp` | Generation-safe handles, strong/weak references, and RAII leases |
| Resources | `include/Engine/Memory/Resources/ResourceManager.hpp` | PMR-aware typed registry, registry identity, generation validation, lifetime pins/leases, and shared resource retention |
| Scene ownership integration | `include/GPlatform/Scene/WorldResourceOwnership.hpp` | In-tree World lifecycle adapter; excluded from standalone EngineMemory install because its Scene lifecycle dependency is owned outside this package |
| Subsystem integration | `integrations/Subsystems/ResourceSubsystemAdapter.hpp`, `ResourceSubsystemAdapter.cpp` | Registers memory/resource services with the subsystem registry |
| Tests | `Tests/Unit/*`, `Tests/Integration/*`, `Tests/Security/*`, `Tests/PackageInstall/*` | Unit, integration, safety, and installed-package consumer validation |
| Diagnostics integration | `GPlatform/Diagnostics/integrations/MemoryDiagnosticsAdapter.cpp` | Diagnostics-owned adapter; remains compiled by the Diagnostics target |

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
