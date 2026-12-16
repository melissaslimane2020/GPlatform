# Architecture File Map — System 79

- `CMakeLists.txt`: interface target and Level 7/Level 8 contract dependencies.
- `include/GPlatform/Audio/TimelineAudioMixer.hpp`: device clock synchronizer, timeline audio mixer, and output bridge.
- `tests/AudioVideoSynchronizationTests.cpp`: clock mapping, drift correction, reverse-frame mapping, and mixer conformance tests.
- `README.md`: module ownership, invariants, and integration contract.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 8 may depend on systems in Level 8 and all lower levels (Levels 1 through 7). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
