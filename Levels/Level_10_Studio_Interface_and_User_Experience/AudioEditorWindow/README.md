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
