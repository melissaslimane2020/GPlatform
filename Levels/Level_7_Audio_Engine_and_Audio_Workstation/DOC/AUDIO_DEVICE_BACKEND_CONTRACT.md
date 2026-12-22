# Audio device backend contract

## Ownership

The canonical platform-neutral device boundary is owned by Level 7, under
`Engine/include/GPlatform/Audio/IAudioDeviceBackend.hpp`. Its public include is:

```cpp
#include <GPlatform/Audio/IAudioDeviceBackend.hpp>
```

No parallel public header tree is permitted. Implementations belong inside Level 7;
platform SDK headers, native handles, backend enums, and third-party device types
must remain in private implementation files.

## Contract

`IAudioDeviceBackend` defines the control-plane lifecycle:

1. `EnumerateDevices` returns opaque backend-issued identifiers and display names.
2. `Open` selects a device (an empty identifier requests the default), accepts a
   requested float32-interleaved stream format, and returns the negotiated format.
3. `Start` begins callbacks only after a successful open.
4. `Stop` stops callbacks while retaining the open device.
5. `Close` releases the device and is idempotent.

Input, output, and duplex directions are represented by
`AudioDeviceDirection`. `AudioDeviceStreamFormat` validates sample rates from
8 kHz through 192 kHz, one through eight channels, and period sizes from 1 through
8192 frames. A backend may reject a valid request when its device cannot satisfy
it; on success it must return the actual negotiated format.

Device identifiers are opaque, backend-scoped runtime tokens. They are not stable
project IDs, asset references, or values that callers may parse. Backend error
codes are likewise opaque diagnostics and must not be treated as operating-system
error constants.

## Threading and real-time rules

Lifecycle and enumeration calls are control-plane operations. A backend instance
must document and enforce its owning control thread. The process callback runs on
the backend's real-time thread and must not block, allocate, perform file/network
I/O, throw, or call lifecycle methods. Buffer pointers are null for directions
not opened; non-null buffers contain interleaved float32 samples.

The contract intentionally contains only standard C++ types. A concrete backend
must translate native device discovery, format negotiation, callback registration,
error reporting, and resource lifetime behind this boundary.

## Verification

`Engine/tests/Audio/AudioDeviceBackendContractTests.cpp` supplies a deterministic
fake implementation and verifies invalid-format rejection, default-device
enumeration, open/start/stop/close transitions, negotiated-format reporting, and
idempotent close. It is registered as `GPlatform.AudioDeviceBackendContract`.

This document and the interface establish the Level 7 API boundary. They do not
claim that every platform has a production adapter or hardware qualification;
those require separate implementation and device evidence.
