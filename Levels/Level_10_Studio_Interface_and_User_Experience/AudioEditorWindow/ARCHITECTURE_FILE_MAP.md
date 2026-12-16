# System 90 — Audio Editor Window: Architecture File Map

| Concern | Authoritative file |
|---|---|
| Public window API and lifecycle | `include/GPlatform/Editor/AudioEditorWindow.hpp` |
| Editor preview voice/controller | `include/GPlatform/Editor/AudioPreviewController.hpp` |
| Window UI and integration implementation | `src/AudioEditorWindow.cpp` |
| Build target and dependencies | `CMakeLists.txt` |
| Ownership and integration contract | `README.md` |

The audio engine, DSP, waveform, automation, and history implementations are dependencies owned by their own Level 7 systems, not duplicate parts of System 90.
