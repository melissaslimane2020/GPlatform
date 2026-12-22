# PCM Buffer Validation Contract

The Level 7 audio boundary validates metadata and computes the complete interleaved
float32 allocation size before resizing, copying, or handing a buffer to an engine.

## Accepted format and allocation limits

- Transport sample rates: 8,000 through 192,000 Hz inclusive.
- Channel counts: 1 through 8, with a concrete supported channel layout required
  wherever a layout is available. A count/layout mismatch is invalid.
- PCM representation: float32 interleaved for engine-owned PCM buffers.
- Maximum block length: 1,048,576 frames.
- Maximum calculated PCM storage per block: 64 MiB.
- Device periods are additionally limited to 8,192 frames.
- Capture packets are additionally limited to 65,536 frames.

## Required validation sequence

1. Validate the sample rate and channel count or explicit channel map.
2. Reject zero or over-limit frame counts.
3. Check frame-count × channel-count against `size_t` overflow.
4. Check sample-count × sizeof(float) against `size_t` overflow.
5. Enforce the 64 MiB block ceiling.
6. Only then allocate, resize, or copy the calculated byte count.

`TryGetAudioPcmBufferSize` is the shared implementation of steps 1-5. It clears
both output sizes on failure. Device process blocks, device stream periods, capture
packets, converter input/output spans, engine timeline storage, and the C PCM read
boundary use this contract.

Native device metadata is untrusted even after a stream starts. Capture validates
each returned packet independently and releases invalid packets without allocating
a destination vector. WASAPI format fields are calculated in 64-bit arithmetic and
checked against their native field widths before conversion.

The canonical engine mix remains 48 kHz. Transport conversion may use supported
native rates, but conversion frame counts and both source/destination storage
requirements are bounded before indexing.

## Regression coverage

`AudioPcmConverterTests` covers valid sizing, zero frames, over-limit frames,
unsupported sample rates, excessive channels, unknown layouts, and invalid enum
values. `AudioDeviceBackendContractTests` covers null storage, mismatched channel
maps, and over-limit process blocks.
