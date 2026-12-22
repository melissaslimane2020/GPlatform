# Lighting

Level 5 owns the backend-neutral light model and GPU upload layout. Level 3
continues to own scene/entity transforms; graphics backends own GPU resources,
buffer binding, synchronization, and command submission.

## Light types and validation

- Directional: non-zero direction, linear RGB color, non-negative intensity.
- Point: position, positive finite range, and constant/linear/quadratic attenuation.
- Spot: point-light fields plus emission direction and inner/outer cone angles in radians.

All components must be finite. Colors and intensity cannot be negative.
Attenuation coefficients must be non-negative and not all zero. Spot angles
must satisfy 0 <= inner <= outer < pi/2. Invalid values are rejected without
mutating the collection.

## Limits

The fixed capacities are 4 directional, 256 point, and 64 spot lights.
Exceeding a capacity returns LightError::CapacityExceeded. Insertion order is
preserved. Disabled lights remain in CPU state but are omitted from GPU counts
and payload.

## GPU contract

BuildGpuUpload() returns a complete, zero-initialized snapshot and makes no
graphics API calls. Every GPU record is 16-byte aligned and consists only of
float4 fields. Header counts are (directional, point, spot, 0).

- Directional: direction, color/intensity, metadata.
- Point: position/range, color/intensity, attenuation.
- Spot: position/range, direction/cos(outer), color/intensity,
  attenuation/cos(inner).

Attenuation is 1/(constant + linear*d + quadratic*d*d); shaders must apply a
small denominator epsilon. Spot cone interpolation uses the uploaded outer
and inner cosines. Shader declarations must match field order and capacities
exactly. Backends own allocation, upload timing, binding, and synchronization.
CPU structs must never be uploaded by assuming their layout matches GPU records.

CMake target: GPlatformLighting (alias GPlatform::Lighting). The owning tests
cover validation, normalization, attenuation/cone packing, disabled filtering,
all capacity boundaries, clearing, and empty snapshots.

## Clustered local-light assignment

The forward baseline exposes 4 directional, 256 point, and 64 spot light slots.
Directional lights remain global; the clustered path spatially assigns the 320
local point/spot slots. The caller transforms each local light position into view
space and supplies its range. The CPU builder conservatively projects each light
sphere into screen tiles and logarithmic depth slices; lights crossing the near
plane are assigned across the viewport to avoid perspective-division misses.

Each cluster stores a bounded list (configurable, default 64). Overflow is never
silent: `overflowCount` reports every omitted assignment for that cluster and
`OverflowedClusterCount()` summarizes affected clusters. The renderer must
treat overflow as a quality/correctness signal and apply its explicit fallback
policy rather than assuming the bounded list is complete. This backend-neutral
builder performs no graphics API calls; GPU upload and synchronization remain
owned by the rendering backend.

`ClusteredLighting.cpp` is part of `GPlatformLighting`. Owning regression
coverage checks point/spot tagging, depth and screen assignment, off-screen and
behind-camera rejection, deterministic capacity overflow, and invalid inputs.
