# GPlatform Creator Studio — DXGI capture milestone

## Implemented in source

- Replaced the GDI StretchBlt capture path with DXGI Desktop Duplication.
- Creates a D3D11 device on the first DXGI adapter and duplicates the requested output index.
- Copies acquired frames to a D3D11 staging texture and reads rows using the mapped RowPitch, avoiding assumptions about tightly packed GPU rows.
- Exposes outputIndex in ScreenRecordingConfig. The current Creator Studio window continues to use output index 0.
- Enables Media Foundation hardware transforms on the Sink Writer. This asks Media Foundation to prefer available hardware transforms.

## Not yet complete or verified

- The current path performs a D3D11 staging-texture CPU readback before supplying RGB32 frames to the Sink Writer. It is GPU-assisted capture, not zero-copy GPU encoding.
- Enabling hardware transforms does not prove that the selected H.264 encoder is hardware-backed. The Sink Writer can select a software transform; actual encoder identity and hardware-only selection remain unimplemented.
- The UI does not yet expose a monitor picker; only the recorder configuration exposes an output index.
- DXGI_ERROR_ACCESS_LOST recovery, output hot-plug handling, multi-adapter output enumeration, scaling/cropping, and long-session audio/video drift correction remain outstanding.
- The current code has not been built with MSVC or tested against real DXGI displays, AAC/H.264 muxing, or playback.

## Required next validation

1. Build the GPlatform target with Visual Studio 2022 on Windows.
2. Test Desktop Duplication on multiple display configurations and handle DXGI access loss.
3. Add an explicit hardware H.264 MFT selection/verification path so the application can report the actual encoder or fail clearly when hardware encoding is required.
4. Validate MP4 output, audio/video timestamps and playback on supported Windows hardware.
