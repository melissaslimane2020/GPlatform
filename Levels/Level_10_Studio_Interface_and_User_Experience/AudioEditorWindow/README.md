# System 90 — Audio Editor Window

**Sole authoritative module:** `Levels/Level_10_Studio_Interface_and_User_Experience/AudioEditorWindow/`

This module owns the Audio Editor desktop window, its public window API, and the editor-only preview controller. No Audio Editor Window implementation or editor preview-controller source is owned elsewhere in the repository.

## Files

- `include/GPlatform/Editor/AudioEditorWindow.hpp` — public window lifecycle, selection, and preview API.
- `include/GPlatform/Editor/AudioPreviewController.hpp` — editor preview voice and per-source transport/control facade.
- `src/AudioEditorWindow.cpp` — Win32 Audio Editor UI, asset selection, waveform editing, mixer/DSP controls, automation, and preview integration.
- `CMakeLists.txt` — standalone `GPlatformAudioEditorWindow` target.
- `README.md` — module ownership and integration contract.

## Integration

The `GPlatformAudioEditorWindow` target links to `GPlatformRuntime` for the shared runtime/audio engine and `GPlatformEditorUI` for theme services. The main Windows editor links this target; it does not compile the window implementation directly.

Audio engine, DSP, waveform, automation, and undo/redo services remain owned by their respective audio-engine modules in Level 7. This module consumes those services; it does not duplicate or relocate engine subsystems.

## Ownership rule

Any future Audio Editor Window implementation, editor preview controller, or window-specific tests belong here. The module is the sole source of truth for System 90.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
