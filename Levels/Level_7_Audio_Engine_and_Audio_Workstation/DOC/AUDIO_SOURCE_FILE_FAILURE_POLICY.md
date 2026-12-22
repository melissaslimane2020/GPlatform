# Audio source file failure and mutation policy

## Status and ownership

This is the normative Level 7 contract for audio source-file admission, decoding,
streaming, and recovery. `VoiceManagement` owns voice admission and decoder
lifetime; `AudioEngine` reports typed outcomes; `AudioQualityDiagnostics`
may consume structured diagnostics. Level 2 remains the authority for project assets,
asset identity, import, and durable asset versions. Level 7 must not silently replace
a missing or changed project asset with a different file at the same path.

This policy defines required behavior. It does not claim that every requirement below
is already implemented. The current `PlayFile` path checks for a regular file,
maps an inaccessible/missing path to `FileNotFound`, rejects decoder-open failures
as `SourceFileRejected`, validates the exposed PCM format, and tears down the
first decoder if the paired non-spatial decoder cannot be initialized. The current
public error enum does not yet distinguish unsupported format, truncation, mutation
during admission, or mutation detected during recovery. Those are implementation
gaps, not reasons to collapse the outcomes in this contract.

## 1. Admission is transactional

A logical voice uses two native decoder paths (spatial and non-spatial). They are one
admission transaction, not two independently publishable resources.

1. Validate request parameters and engine/bus availability before publishing a voice.
2. Resolve the source path and require a readable regular file. A directory, dangling
   symlink, inaccessible path, or missing path is not an audio source.
3. Capture a source snapshot before decoder initialization. The snapshot must include
   a stable file identity where the platform exposes one, byte size, and high-resolution
   modification time. A path string alone is not identity.
4. Initialize both decoder paths and query the original source format. Reject zero
   channels/rate, unknown or unsupported sample formats, impossible dimensions, and
   decoder metadata that violates the supported format contract.
5. Re-read the source snapshot after both decoder paths are initialized. If identity,
   size, or modification time changed, destroy both decoder paths and reject the
   admission as `SourceChangedDuringLoad`. Do not publish a voice or begin playback.
6. Only after all checks succeed may the voice enter the engine registry and become
   playable. Any failure rolls back both decoder paths, reservations, handles, and
   counters exactly once.

No partially initialized voice is observable through `FindVoiceById`, voice
counts, playback events, or the real-time graph.

## 2. Required failure classification

| Condition | Required result | Voice publication | Recovery |
|---|---|---|---|
| Path absent, not a regular file, or inaccessible before open | `FileNotFound` / source-access diagnostic | No | Retry only after caller supplies/revalidates an accessible source |
| Container/codec is not supported by the configured decoder | `UnsupportedFormat` | No | No automatic retry; changing codec/decoder is an explicit asset operation |
| Header/metadata is malformed or decoder rejects the source | `SourceFileRejected` | No | No |
| Declared payload exceeds available bytes, premature EOF, or decoder reports truncated input | `TruncatedSource` | No | No automatic retry against the same snapshot |
| Decoder opens but cannot expose a valid supported PCM format | `DecoderInitializationFailed` | No | No |
| Source snapshot changes between the pre-open and post-open checks | `SourceChangedDuringLoad` | No | Re-resolve and retry as a new admission only |
| Read/decoder failure after a voice has been published | transition that voice to `Failed` and publish one failure event | Existing voice remains registered but inaudible | Explicit recovery only if source identity still matches |
| Source missing or changed when explicit decoder recovery begins | `RecoveryFailed` with source-change detail; voice remains `Failed` | Existing failed voice only | No retry loop; caller must resolve a new asset/version |

Native decoder result codes must be retained in `AudioPlaybackError.nativeResult`
when available. The stable error code and message must not depend on parsing a
localized native error string. If the decoder cannot reliably distinguish unsupported
from malformed input, report `SourceFileRejected` with the native result and a
diagnostic detail; never guess a more specific category.

## 3. Truncated and corrupt input

- A decoder must never be allowed to read beyond the bounds of its input abstraction.
- A short read is not successful end-of-stream unless the container/codec explicitly
  defines that boundary as a valid end. Unexpected EOF is a source failure.
- A decoder that has emitted valid frames and then encounters malformed/truncated
  data must stop producing source frames. The affected voice becomes `Failed`;
  the engine must not reinterpret the unread tail as silence and report normal
  completion.
- The output callback remains real-time safe: it emits silence for the failed source
  for the remainder of the requested block, updates only bounded/atomic state, and
  queues diagnostic/control-plane work. It must not stat files, reopen decoders,
  allocate, log synchronously, or block.
- Already mixed output from earlier blocks is not rolled back. Other voices, buses,
  the device endpoint, and the mixer graph continue normally.
- Cleanup and decoder destruction occur on the owning control thread after callback
  quiescence, never inside the audio callback.

## 4. File changes during use

A source is versioned by its captured file snapshot, not merely by its path.

### During admission

A change detected between the before/after snapshots aborts the complete admission.
The engine must not combine a spatial decoder opened against one version with a
non-spatial decoder opened against another.

### After successful admission

- The active voice remains bound to the original opened decoder/source instance. It
  must never silently close and reopen by path to pick up new bytes.
- A path replacement (atomic rename/new file at the same path) is a new asset version.
  Existing voices continue only if their opened handles still refer to the original
  object; new admissions resolve the new object.
- In-place modification or truncation that causes a subsequent decoder read failure
  fails only the affected voice as described above. It must not yield mixed frames
  from old and new versions without an explicit version boundary.
- If the platform/decoder cannot guarantee stable reads from an opened source, the
  implementation must use an immutable staged snapshot for streaming, or reject
  streaming for that source. It must not claim snapshot isolation it cannot provide.
- A file watcher may accelerate change detection but is not authoritative: watcher
  notifications can be coalesced or lost. The file identity/version check at the
  actual open/recovery boundary remains mandatory.

### Explicit decoder recovery

Recovery is not a way to follow a path to whatever file happens to exist now.
Before recreating either decoder, compare the current source identity/version with the
voice's captured snapshot. A mismatch fails recovery with `RecoveryFailed` and
does not replace the voice source. To adopt the new file, the caller must stop/release
the old voice and create a new voice from the newly resolved asset version.

## 5. State, events, and diagnostics

- Initial admission failure returns an empty `AudioVoice` and a typed last-error
  result; it does not create a transient `Failed` voice.
- Runtime read/decode failure transitions only the owning live voice to `Failed`
  and publishes exactly one `Failed` playback event for that failure episode.
- `Failed` is not `Finished`. Failed playback must not enter normal completion
  history or be reported as a successful natural end.
- `Invalidated` remains terminal. A released, finished, foreign, or stale handle
  cannot reopen a decoder.
- Diagnostics include stable error code, native result, source asset/path identifier,
  captured and observed file version metadata where available, stream/voice identity,
  and whether failure occurred during admission, playback, or recovery.
- Do not expose absolute machine-specific paths in user-facing diagnostics when a
  project-relative asset identifier is available. Preserve the native path internally
  only where needed for the decoder and actionable developer diagnostics.
- Repeated reads after a terminal source failure must not flood events or log output.
  Counters may aggregate repeats while one failure event identifies the transition.

## 6. Threading and resource-safety requirements

- File metadata queries, hashing/staging, file I/O, decoder initialization, and
  decoder destruction belong to a control/worker thread.
- The real-time callback performs no filesystem access, locks, decoder recreation,
  blocking synchronization, unbounded work, or memory allocation.
- A published decoder context remains alive until callback admission is closed and
  all in-flight readers have quiesced.
- Rollback and destruction are idempotent. Every acquired native decoder, file
  handle, staged snapshot, and memory reservation is released exactly once.
- A source failure is isolated to its voice. It does not restart or invalidate the
  native output device and does not destroy unrelated voices or DSP/mixer state.

## 7. Deterministic verification matrix

The implementation must provide deterministic tests using temporary files and a
controllable source/decoder seam. Tests must not depend on timing races, external
codecs, network filesystems, or physical audio devices.

| Test | Setup | Required assertion |
|---|---|---|
| Missing source | Nonexistent path | Empty voice; `FileNotFound`; no resource/reservation leak |
| Non-regular source | Directory path | Same fail-closed behavior as inaccessible source |
| Unsupported container/codec | Valid bytes with unsupported signature | `UnsupportedFormat` or documented generic rejection; no voice |
| Corrupt header | Deterministic malformed header | `SourceFileRejected`; no partial publication |
| Truncated payload | Valid header with declared payload longer than bytes | `TruncatedSource`; no out-of-bounds read |
| Truncation during streaming | Decoder seam returns valid frames then unexpected EOF | One `Failed` event; later block is silent; other voices continue |
| Mutation between decoder opens | Mutate snapshot after first decoder initializes | Admission rejected; both decoders and reservations rolled back |
| Replacement at same path | Atomically replace file after first admission | Existing voice remains bound to old opened source; new admission sees new version |
| In-place mutation during stream | Mutate/truncate source through deterministic seam | Affected voice fails; no mixed-version continuation |
| Mutation before recovery | Change identity/size/version then call recovery | Recovery rejected; old voice remains `Failed` |
| Release during failure handling | Release before queued failure work is applied | No resurrection, use-after-free, or event against an invalidated handle |
| Isolation | One bad source plus one valid active voice | Valid voice continues; device and mixer remain running |
| Callback safety | Trigger failure while tracking callback operations | No filesystem calls, allocation, lock, decoder teardown, or blocking in callback |

Every failure test must also assert native-resource ownership counters return to the
expected baseline and that the error is stable across repeated runs. The mutation
tests use an injected deterministic hook at the exact admission/recovery boundary,
not sleeps or probabilistic filesystem races.

## 8. Current implementation gap

At the time this policy is introduced, the public `AudioPlaybackErrorCode` enum
contains `FileNotFound`, `SourceFileRejected`, and
`DecoderInitializationFailed`, but not the more specific codes above. The current
`PlayFile` implementation opens the spatial and non-spatial decoder paths
separately and checks decoder format validity, but it does not establish the complete
before/after file-version transaction or a deterministic runtime mutation policy.
The existing malformed-source regression covers decoder rejection only; it does not
prove truncation, unsupported-format classification, mutation isolation, or recovery
version matching.

Do not mark this policy fully implemented until the error model, file snapshot
verification, runtime failure handoff, deterministic tests, and audio-only CMake/CTest
run are complete. GitHub Actions/workflows are not part of this verification.
