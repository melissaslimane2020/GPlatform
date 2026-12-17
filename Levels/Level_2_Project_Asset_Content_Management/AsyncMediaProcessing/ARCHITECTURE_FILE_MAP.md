# Asynchronous Media Processing — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Public job and snapshot contract | `include/GPlatform/Project/MediaProcessingService.hpp` |
| Background workers, priority scheduler, retry/backoff, persistence and recovery | `src/MediaProcessingService.cpp` |
| Injectable platform backend contract | `include/GPlatform/Project/IMediaProcessingBackend.hpp` |
| Windows BCrypt, WIC, Media Foundation decode, and atomic publication | `src/WindowsMediaProcessingBackend.cpp` |
| Progress and cancellation | `src/MediaProcessingService.cpp` |
| Artifact orchestration and cache lookup | `src/MediaProcessingService.cpp` |
| Image/video thumbnails and decoded audio waveforms | `src/WindowsMediaProcessingBackend.cpp` |
| Atomic artifact publication and content-derived output namespace | `src/MediaProcessingService.cpp` |
| Cache lookup, hit accounting, LRU touch, and quota eviction | `include/GPlatform/Project/MediaArtifactCache.hpp`, `src/MediaArtifactCache.cpp` |
| CTest integration and scheduler/retry/recovery/stress/security/video regressions | `CMakeLists.txt`, `tests/MediaProcessingTests.cpp` |
| Processing regression coverage | `tests/MediaProcessingTests.cpp` |
| Runtime source and include integration | `CMakeLists.txt` |

This is the only owner of media-specific asynchronous processing in GPlatform.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
