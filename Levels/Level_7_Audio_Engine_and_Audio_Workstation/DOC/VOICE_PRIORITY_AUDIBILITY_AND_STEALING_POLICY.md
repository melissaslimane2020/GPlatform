# Voice priority, audibility, protection and deterministic stealing policy

**Owner:** Level 7 — `VoiceManagement/` (System 65)  
**Implementation:** `VoiceManagement/src/Audio/AudioEngine.cpp`  
**Policy helper:** `VoiceManagement/include/GPlatform/Audio/AudioVoicePriorityPolicy.hpp`  
**Verification:** `Engine/tests/Audio/AudioStandaloneTests.cpp`

## 1. Scope and invariants

This policy governs the global voice-capacity allocator in `AudioEngine::PlayFile`. Voice management remains the sole owner of allocation, virtualization and stealing. The policy is evaluated on the engine control thread while the engine state mutex is held; it is never run from the real-time audio callback.

- Only a currently playing, initialized, stealable voice is a global stealing candidate.
- A voice with `AudioPlaybackOptions::stealable == false` (or `AudioVoice::SetStealable(false)`) is protected and is never selected.
- Paused and future-scheduled voices are reservations, not victims.
- Virtualized voices do not consume an active native voice slot and are not global capacity victims.
- A future-scheduled incoming request cannot evict a currently audible voice before its scheduled start.
- The incoming request is committed before the selected victim is destroyed. Failed initialization therefore cannot silence an existing voice.

## 2. Priority contract

Priority is a finite normalized value in `[0, 1]`; larger values mean more important. Invalid values are rejected at request/update boundaries.

A new request may steal only when its priority is **strictly greater** than the selected victim's priority. Equal priority never causes eviction, even when the new request is quieter or louder. Priority is the first ranking dimension and cannot be overridden by audibility.

The victim ordering is ascending (least protected first):

1. Lower priority.
2. Lower estimated audibility, only when priority is equal.
3. Earlier `startEngineFrame`, only when priority and audibility are equal.
4. Lower immutable voice identity, only when all preceding fields are equal.

The last comparison is mandatory: frame-based age can tie when voices start in the same engine callback. Container iteration order, pointer address, hash order and thread scheduling are never tie-breakers.

## 3. Audibility estimate

The allocator uses a deterministic linear-gain estimate, clamped to `[0, 4]`, rather than a binary in-range/out-of-range test. The estimate includes:

- Per-voice volume.
- Voice-group gain, with a muted group contributing zero.
- Current envelope gain when an envelope is active.
- Acoustic occlusion transmission/gain.
- Spatial blend and distance attenuation.
- The gain and mute state of the routed bus and its parent-bus path.

For a spatial voice, distance attenuation is 1 at/below `minDistance`, 0 at/above `maxDistance`, and linearly interpolated between them. The spatial gain combines the two native render paths: `cos(spatialBlend * π/2)` for the non-spatial path plus `sin(spatialBlend * π/2) * distanceGain` for the spatial path. The pinned listener is used when set; otherwise the nearest configured listener is selected, with the lowest listener index winning an exact distance tie. A non-spatial voice uses a spatial gain of 1.

This is an allocator estimate, not a promise of measured acoustic loudness. Content waveform, frequency masking, downstream external processing and listener perception are not inferred. It must not perform DSP, decode samples, inspect waveform data, or wait for the callback. A muted group/bus or fully occluded/out-of-range spatial voice receives zero estimated audibility.

## 4. Protected voices and failure behavior

Protection is an absolute exclusion from global stealing, not a priority bonus. Protected voices remain active even if their priority and estimated audibility are both lower than the incoming request. When every active voice is protected, paused, scheduled, or otherwise ineligible, the new request is rejected with `VoiceLimitReached`; existing playback is unchanged.

Concurrency-rule replacement remains a separate admission constraint. It must not bypass `stealable == false`, and a request must satisfy every applicable concurrency rule with one consistent victim before any victim is destroyed. For `ReplaceOldest`, equal start frames are resolved by lower immutable voice identity. For `ReplaceLowestPriority`, the same priority/audibility/age/identity ordering is used, and the incoming priority must be strictly greater than the selected member.

## 5. Determinism and diagnostics

The selection comparator is a pure policy helper and has no access to clocks, random generators, addresses or containers. Equal-priority candidates are compared using audibility, age, then stable voice identity. Incoming-priority comparison is strict.

The existing `AudioVoiceStealingStats` counters continue to report candidate evaluations, eligible victims, protected/reservation exclusions, audibility-based selections, age/final deterministic tie-break selections, and the selected priority/audibility/distance. These counters are control-plane diagnostics and are not read or written by the real-time callback.

## 6. Verification requirements

The owner test suite must cover:

- Priority outranks audibility.
- At equal priority, quieter effective audibility is selected.
- At equal priority and audibility, older start frame wins.
- Same-frame ties resolve by immutable voice identity.
- Equal incoming priority is rejected; strictly higher priority is admitted.
- Protected, paused and scheduled voices are never selected.
- Muted groups/buses, envelope gain, occlusion and spatial attenuation affect the estimate.
- No eligible victim rejects the incoming request without disturbing existing playback.
- The new voice is fully initialized before a victim is stopped.

Run the standalone audio profile and `GPlatform.AudioStandalone` test before claiming runtime verification. This document defines the contract; it does not certify an unrun build or a physical audio backend.
