# Audio clock domains

A frame number is meaningful only with its clock domain and sample rate. The four
domains are independent and must never be compared as raw integers.

| Domain | Owner | Meaning |
|---|---|---|
| Device output | Level 7 output-device callback | Frames submitted to the initialized device callback stream. |
| Engine mix | Level 7 AudioEngine | Absolute PCM frames processed by the engine graph. |
| Audio source | Individual Level 7 AudioVoice | Decoder cursor frames in the source native sample rate. |
| Workstation timeline | Level 7 Workstation session | Clip placement and duration frames in the session sample rate. |

AudioEngine::GetClockSnapshot() returns device-output and engine-mix positions.
AudioVoice::GetSourceClockSnapshot() returns the native source cursor/rate paired
with a current engine-mix anchor. AudioWorkstationSession::GetTimelineClockPosition()
returns a position in the session timeline domain.

## Device output clock qualification

The miniaudio output-device callback counts each requested output frame block and
records a monotonic host timestamp. The frame count is cumulative only within one
device stream generation. Reopening/recovering the output device resets the
device-frame counter and increments deviceOutputGeneration; the engine-mix clock
continues because the mixer graph is preserved.

This is a software device-callback clock, not a hardware DAC presentation clock.
It does not claim a native hardware sample counter, acoustic presentation time,
or cross-device synchronization. Those require a concrete platform backend's
trustworthy hardware clock and latency information. The monotonic timestamp is
never wall-clock time. In noDevice offline-render mode, the device clock is
unavailable while the engine-mix clock remains valid.

## Conversion and synchronization

- Never compare frame numbers from different domains directly.
- Sample-rate conversion alone does not establish a common epoch.
- AudioClockMapping requires explicit source/target anchor frames and rates. Its
  anchors must be refreshed when a device stream generation or transport mapping
  changes. Conversion is deterministic and rejects arithmetic overflow.
- Workstation clip timelineStartFrame and durationFrames use the session rate.
  sourceStartFrame uses sourceSampleRate.
- Trim and split convert timeline deltas to source frames and persist a
  fractional remainder, preventing repeated small edits from accumulating
  rounding drift.
- Session schema v2 stores source rates and fractional remainders. Schema v1
  remains readable by migrating its historical same-rate assumption to the
  session sample rate and a zero remainder.

## Real-time boundary

The device callback performs bounded atomic counter updates and a monotonic
timestamp sample after rendering its output block. It does not acquire the engine
mutex, allocate, log, or access workstation state. Snapshots and mappings are
queried or evaluated off the real-time callback thread.

## Frame position to time

Frame-to-time conversion is defined from an **absolute** frame position and its
sample rate. The canonical representation is the exact rational pair
`wholeSeconds + fractionalFrames / sampleRate`, exposed as
`AudioFrameTime` by `AudioFrameToTime` and `AudioClockPosition::Time()`.
The integer quotient and remainder preserve the exact frame boundary; conversion
to `double` seconds is only a presentation convenience.

Do not advance a clock by repeatedly adding a rounded callback duration (for
example, a truncated nanosecond count for every 128-frame block). Always derive
the timestamp from the cumulative absolute frame position. This prevents
per-callback rounding error from accumulating. `AudioFrameTime::ToNanoseconds`
is an explicitly lossy floor conversion for APIs that require integer
nanoseconds; keep the rational value as the source of truth. Invalid sample
rates and nanosecond overflow are reported as failures.
