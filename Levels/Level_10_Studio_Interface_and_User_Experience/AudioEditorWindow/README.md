# System 90 — Audio Editor Window

**Sole authoritative UI module:** `Levels/Level_10_Studio_Interface_and_User_Experience/AudioEditorWindow/`

This module owns the Audio Editor desktop window, its public window API, and its Win32/theme presentation. Audio preview-voice lifetime and per-source transport/control behavior are owned by Level 7's `Workstation/` module and consumed through `GPlatformAudioWorkstation`. The UI module does not duplicate audio-domain control logic.

## Files

- `include/GPlatform/Editor/AudioEditorWindow.hpp` — public window lifecycle, selection, and preview API.
- `GPlatform/Audio/AudioPreviewController.hpp` in Level 7 — shared preview-voice and per-source transport/control contract, provided by `GPlatformAudioWorkstation`.
- `src/AudioEditorWindow.cpp` — Win32 Audio Editor UI, asset selection, waveform editing, mixer/DSP controls, automation, and preview integration.
- `CMakeLists.txt` — standalone `GPlatformAudioEditorWindow` target.
- `README.md` — module ownership and integration contract.

## Integration

The `GPlatformAudioEditorWindow` target links to `GPlatformRuntime` for the shared runtime/audio engine, `GPlatformEditorUI` for theme services, and `GPlatformAudioWorkstation` for the Level 7 preview-control contract. The main Windows editor links this target; it does not compile the window implementation directly.

Audio engine, DSP, waveform, automation, and undo/redo services remain owned by their respective audio-engine modules in Level 7. This module consumes those services; it does not duplicate or relocate engine subsystems.

## Ownership rule

Future Audio Editor Window presentation code and window-specific tests belong here. Audio preview-control behavior must remain in Level 7 Workstation. This module is the sole source of truth for System 90's UI adapter.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
