# System 90 — Audio Editor Window: Architecture File Map

| Concern | Authoritative file |
|---|---|
| Public window API and lifecycle | `include/GPlatform/Editor/AudioEditorWindow.hpp` |
| Editor preview voice/controller contract | `Levels/Level_7_Audio_Engine_and_Audio_Workstation/Workstation/include/GPlatform/Audio/AudioPreviewController.hpp` |
| Window UI and integration implementation | `src/AudioEditorWindow.cpp` |
| Build target and dependencies | `CMakeLists.txt` |
| Ownership and integration contract | `README.md` |

The audio engine, DSP, waveform, automation, and history implementations are dependencies owned by their own Level 7 systems, not duplicate parts of System 90.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
