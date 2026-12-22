# Audio Frame Quantization Contract

## Canonical coordinate

Audio editing and playback positions are unsigned integer frame positions in an explicitly named sample-rate domain. A time value is converted once at the boundary into that domain; clip positions, loop boundaries, and automation keys are then stored and compared as integer frames. Do not repeatedly convert a rounded duration and add it to a previously rounded position.

## Deterministic rounding

`AudioTimeToFrame` and `AudioFrameToTime` use integer quotient/remainder arithmetic. Their default policy is **round to nearest, exact ties upward** for non-negative positions. Callers that need a directed bound must explicitly select `Floor` or `Ceil`. A zero rate, invalid timebase, or result overflow returns failure and leaves the output zero. No floating-point environment, compiler rounding mode, or platform-specific `llround` behavior participates.

- Nearest/ties-up is the canonical policy for a user-authored point or playhead conversion.
- Floor is used only when an operation must not move beyond the preceding boundary.
- Ceil is used only when an operation must not begin before the requested time.
- Conversion is from an absolute time value. Never round each audio callback/block duration and accumulate it.

## Segments and loop points

All ranges are half-open: `[startFrame, endFrame)`. The start is included and the end is excluded. A range is valid exactly when `startFrame < endFrame`; adjacent ranges may share an endpoint without overlap. The same rule applies to source ranges, timeline clip ranges, selection ranges, and loop regions. The loop end is the first frame not played in the current iteration; the next iteration resumes at the loop start. A zero-length or reversed loop is invalid, not an implicit full-file loop.

Clip duration and endpoint arithmetic must be checked for unsigned overflow before forming `start + duration`. Source and timeline ranges are validated independently because they may use different sample-rate domains. Splitting preserves the exact source-frame conversion remainder so repeated trims/splits do not accumulate quantization loss.

## Snapping and automation identity

Grid snapping is an explicit editing operation, never an implicit side effect of loading, playback, serialization, or sample-rate conversion. `SnapAudioFrame` rounds to the nearest grid multiple with exact ties toward the later grid point; a zero grid or overflow fails.

Automation keys are stored at absolute integer frames. A time-authored key uses the same nearest/ties-up conversion once, then keeps that frame as its canonical identity. Keys are strictly ordered by frame; inserting at an existing frame replaces that key rather than creating a duplicate. Persisted automation binding identity is the tuple `(targetKind, targetId, effectIndex, parameter)`; UI row order, pointers, and floating-point display time are not identities. Reordering a UI list therefore cannot retarget automation.

## Verification

`AudioAutomationTests` covers exact ties, directed rounding, frame-grid ties, invalid grids, half-open range boundaries, arithmetic overflow, and time-authored automation keys. `AudioWorkstationSession::IsValid` applies checked endpoint arithmetic and validates both source and timeline half-open ranges.
