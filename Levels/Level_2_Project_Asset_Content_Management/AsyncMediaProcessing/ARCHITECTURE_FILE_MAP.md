# Asynchronous Media Processing — Architecture File Map

| Concern | Authoritative file |
|---|---|
| Public job and snapshot contract | `include/GPlatform/Project/MediaProcessingService.hpp` |
| Background workers, queue and job lifecycle | `src/MediaProcessingService.cpp` |
| Progress and cancellation | `src/MediaProcessingService.cpp` |
| Thumbnail and waveform generation | `src/MediaProcessingService.cpp` |
| Processing regression coverage | `tests/MediaProcessingTests.cpp` |
| Runtime source and include integration | `CMakeLists.txt` |

This is the only owner of media-specific asynchronous processing in GPlatform.
