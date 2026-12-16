# GPlatform Creator Studio — DXGI capture milestone

## Implemented in source

- Replaced the GDI StretchBlt capture path with DXGI Desktop Duplication.
- Creates a D3D11 device on the first DXGI adapter and duplicates the requested output index.
- Copies acquired frames to a D3D11 staging texture and reads rows using the mapped RowPitch, avoiding assumptions about tightly packed GPU rows. The recorder crops the bottom/right edge when an odd display dimension must be reduced to an even H.264 frame size.
- Exposes outputIndex in ScreenRecordingConfig and adds a Creator Studio display selector populated from attached outputs on the first DXGI adapter. The selected output's dimensions and index are passed into the recorder.
- Creates a Media Foundation DXGI device manager from the D3D11 capture device and supplies it to the Sink Writer, while enabling hardware transforms.
- After `BeginWriting`, queries `IMFSinkWriterEx::GetTransformForStream` for the video stream and accepts startup only when the selected video encoder exposes `MFT_ENUM_HARDWARE_URL_Attribute`. The selected MFT friendly name is shown in Creator Studio; a software encoder or an uninspectable encoder causes startup to fail rather than silently falling back.

## Not yet complete or verified

- The current path performs a D3D11 staging-texture CPU readback before supplying RGB32 frames to the Sink Writer. It is GPU-assisted capture, not zero-copy GPU encoding.
- The Sink Writer still chooses the matching encoder; this implementation does not pin a vendor-specific encoder CLSID. It verifies the actual selected H.264 MFT and refuses to start if that MFT does not expose the hardware URL attribute. A hardware MFT's presence is verified at runtime on the target machine, not by source inspection alone.
- The display picker currently enumerates outputs on DXGI adapter 0 only. It does not yet cover all adapters or refresh automatically after hot-plug.
- DXGI_ERROR_ACCESS_LOST now triggers a one-shot duplication/device reinitialization attempt; if it fails, recording stops with the returned HRESULT. Output hot-plug recovery, re-enumeration while the window is open, multi-adapter output enumeration, scaling/cropping, and long-session audio/video drift correction remain outstanding.
- The current code has not been built with MSVC or tested against real DXGI displays, hardware encoder selection, AAC/H.264 muxing, or playback.

## Required next validation

1. Build the GPlatform target with Visual Studio 2022 on Windows.
2. Test Desktop Duplication on multiple display configurations and handle DXGI access loss.
3. Build and run on Windows systems with supported hardware H.264 encoders; verify the displayed encoder identity, startup failure on systems without a hardware H.264 encoder, MP4 playback, and audio/video synchronization.

## GPlatform level architecture and canonical placement

- **Canonical system location:** `Levels/` is the sole official home for every system, subsystem, feature module, or future addition that belongs to one of GPlatform's defined level domains. Place it under its owning `Levels/Level_N_.../` directory and module; never create a parallel authoritative implementation elsewhere.
- **Narrow exception:** content may remain outside `Levels/` only when it is genuinely repository-wide infrastructure or project governance/documentation that does not belong to any system/domain represented by the Levels hierarchy. Convenience, historical location, or cross-level consumption alone is not an exception.
- **Dependency direction:** systems may consume same-level systems through explicit acyclic public contracts and all lower-level systems through their published contracts. They must not depend on higher levels.
- **Upward impact:** lower-level contract changes can directly affect higher-level consumers. Record affected consumers, compatibility expectations, migration notes, and verification evidence.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
