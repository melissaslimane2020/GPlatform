# GPlatform Creator Studio — DXGI capture milestone

## Implemented in source

- Replaced the GDI StretchBlt capture path with DXGI Desktop Duplication.
- Creates a D3D11 device on the first DXGI adapter and duplicates the requested output index.
- Copies acquired frames to a D3D11 staging texture and reads rows using the mapped RowPitch, avoiding assumptions about tightly packed GPU rows. The recorder crops the bottom/right edge when an odd display dimension must be reduced to an even H.264 frame size.
- Exposes outputIndex in ScreenRecordingConfig and adds a Creator Studio display selector populated from attached outputs on the first DXGI adapter. The selected output's dimensions and index are passed into the recorder.
- Enables Media Foundation hardware transforms on the Sink Writer. This asks Media Foundation to prefer available hardware transforms.

## Not yet complete or verified

- The current path performs a D3D11 staging-texture CPU readback before supplying RGB32 frames to the Sink Writer. It is GPU-assisted capture, not zero-copy GPU encoding.
- Enabling hardware transforms does not prove that the selected H.264 encoder is hardware-backed. The Sink Writer can select a software transform; actual encoder identity and hardware-only selection remain unimplemented.
- The display picker currently enumerates outputs on DXGI adapter 0 only. It does not yet cover all adapters or refresh automatically after hot-plug.
- DXGI_ERROR_ACCESS_LOST now triggers a one-shot duplication/device reinitialization attempt; if it fails, recording stops with the returned HRESULT. Output hot-plug recovery, re-enumeration while the window is open, multi-adapter output enumeration, scaling/cropping, and long-session audio/video drift correction remain outstanding.
- The current code has not been built with MSVC or tested against real DXGI displays, AAC/H.264 muxing, or playback.

## Required next validation

1. Build the GPlatform target with Visual Studio 2022 on Windows.
2. Test Desktop Duplication on multiple display configurations and handle DXGI access loss.
3. Add an explicit hardware H.264 MFT selection/verification path so the application can report the actual encoder or fail clearly when hardware encoding is required. The current Sink Writer setting is only an enable/preference flag, not proof of hardware encoder selection.
4. Validate MP4 output, audio/video timestamps and playback on supported Windows hardware.
