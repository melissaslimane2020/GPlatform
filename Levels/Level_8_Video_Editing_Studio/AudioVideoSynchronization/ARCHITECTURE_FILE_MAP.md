# Architecture File Map — System 79

- `CMakeLists.txt`: interface target and Level 7/Level 8 contract dependencies.
- `include/GPlatform/Audio/TimelineAudioMixer.hpp`: device clock synchronizer, timeline audio mixer, and output bridge.
- `tests/AudioVideoSynchronizationTests.cpp`: clock mapping, drift correction, reverse-frame mapping, and mixer conformance tests.
- `README.md`: module ownership, invariants, and integration contract.
