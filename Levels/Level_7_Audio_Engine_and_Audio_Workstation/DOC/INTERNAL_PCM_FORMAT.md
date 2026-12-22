# Canonical internal PCM format

**Owner:** Level 7, Audio DSP system (shared PCM contract)  
**Public contract:** `AudioDSP/include/GPlatform/AudioDSP/AudioPcmFormat.hpp`

## Normative format

The engine's internal PCM representation is IEEE-754 float32, interleaved by frame, with an internal sample rate of exactly 48,000 Hz. The nominal normalized signal range is [-1.0, +1.0]. DSP stages may use temporary headroom above that range; the output boundary is responsible for final limiting/clipping policy. NaN and infinity must be sanitized or rejected at untrusted PCM ingress and must never be allowed to poison meters or device output.

A frame contains one sample for every channel. For interleaved data, the order is:

`frame0.channel0, frame0.channel1, ... frame1.channel0, frame1.channel1, ...`

The supported channel layouts and their exact order are:

| Layout | Channels | Ordered speakers |
|---|---:|---|
| Mono | 1 | FC |
| Stereo | 2 | FL, FR |
| Quad | 4 | FL, FR, BL, BR |
| 5.1 | 6 | FL, FR, FC, LFE, BL, BR |
| 7.1 | 8 | FL, FR, FC, LFE, BL, BR, SL, SR |

A channel count alone is not a channel layout. Code must carry a known layout when interpreting or routing PCM. Unknown layouts and count/layout mismatches are invalid; no silent channel dropping, duplication, or reordering is permitted.

## Sample-rate policy

- Internal engine, DSP and mix buffers are fixed at 48 kHz.
- Source and native-device transport rates from 8 kHz through 192 kHz are accepted at ingress/egress boundaries when the backend supports them.
- Any non-48-kHz stream must be resampled at the boundary before it enters the internal engine/DSP/mixer path, and converted back only at the output boundary when required by the negotiated device format.
- A backend's negotiated rate is not permission to mutate the engine's internal rate.
- Unsupported rates are rejected, not rounded or silently clamped.

## Ownership and real-time behavior

The contract is owned by Level 7. Importers and capture providers may produce valid transport PCM at a supported native rate, but the engine owns conversion into its canonical mix format. Device backends own native negotiation and report the negotiated transport format; they do not redefine the internal format.

Resampling, allocation, decoder work and format negotiation must not run on the real-time device callback unless a separately qualified, preallocated bounded converter is explicitly used. Prepare conversion state on a control/worker thread and publish it through the existing safe callback handoff.

## Acceptance rules

- Reject an unknown channel layout, unsupported sample rate, unsupported sample type, or unsupported interleaving.
- Require the channel count to match the declared layout.
- Require exactly 48 kHz before a buffer enters the engine's internal mix/DSP path.
- Preserve source/device rate metadata on boundary packets so timestamps and frame positions remain interpretable.
- Keep frame counts distinct from sample counts; interleaved sample count is frames multiplied by channel count.

## Boundary conversion implementation

`AudioPcmConverter` in `AudioDSP/include/GPlatform/AudioDSP/AudioPcmConverter.hpp` is the platform-neutral block converter for explicit PCM ingress/egress. It validates both endpoint formats, computes destination frame budgets with upward rounding, uses a 32-tap Blackman-windowed sinc low-pass resampler, and applies a documented speaker matrix. LFE is not folded into full-range channels. The converter is allocation-free while processing and operates on a complete finite contiguous block. It clamps sample indices at the two block edges, so it must not be called independently on successive live callback chunks where edge transients would repeat. Streaming source/device conversion remains in miniaudio's stateful prepared converters; this helper is for explicit offline/worker-thread PCM block conversion, not callback work. It converts native U8/S16/packed S24/S32/F32/F64 scalar samples to and from normalized float32; packed S24 is little-endian, while 16/32-bit integer and floating scalar values use host byte order.

The live engine's encoded-source path remains owned by miniaudio's resource manager. `AudioEngine::Initialize` now sets its resource-manager linear resampler low-pass order to `MA_MAX_FILTER_ORDER`, so decoded source streams are filtered before rate reduction with the strongest built-in linear-filter setting. The separately recreated output `ma_device` uses the same maximum low-pass order for conversion from the 48 kHz engine mix stream to the negotiated native device rate. Device format negotiation and conversion remain inside miniaudio, outside the application callback; the engine callback continues to exchange float32 interleaved frames only.

`AudioPcmConverterTests.cpp` measures passband level, stopband alias rejection, upsampling DC stability, 5.1-to-stereo and mono-to-stereo routing, native sample format saturation/NaN handling, and invalid/undersized buffer rejection. The test is registered as `GPlatform.AudioDSP.PcmConverter`. This is deterministic software qualification; hardware-specific device channel maps and driver conversion still require the platform qualification matrix.
