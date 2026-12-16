# System 65 — Voice Management

**Sole authoritative module:** `Levels/Level_7_Audio_Engine_and_Audio_Workstation/VoiceManagement/`

This module owns the AudioEngine public header and implementation translation unit because the existing voice-management implementation is deeply integrated with the engine's private voice state and lifecycle. The public include remains `GPlatform/Audio/AudioEngine.hpp` for source compatibility; its owning file now lives here.

## Owned capabilities

- Voice priority values and bounded priority-ordered request scheduling.
- Global voice budgets, allocation admission and memory reservations.
- Voice stealing with protection rules, priority ordering, audibility and age tie-breaks.
- Virtual voices, distance-based virtualization and budget-aware reactivation.
- Source/category/group concurrency limits and replacement policies.
- Named voice-group volume, mute, stop and live statistics.
- Voice lifecycle, allocation, stealing and virtualization diagnostics.

## Integration boundary

The module is registered by the Level 7 CMake file. The Audio library consumes its source and public include directory; shared DSP, automation, playback-C ABI and other engine support headers remain in their respective Level 7 modules. Existing consumers continue to include `GPlatform/Audio/AudioEngine.hpp`.

No build or workflow was run as part of this migration.
